#include "nxctl.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "args.h"

NxctlConfig g_config = { .token = "", .port = 6000 };
u32 g_cur_client_id;
bool g_cur_framed;

static Client clients[MAX_CLIENTS];
static u32 next_id = 1;
static Mutex clients_mutex;

static char cmd_err[160];

static void trim(char* s)
{
    char* end = s + strlen(s);
    while (end > s && (end[-1] == '\r' || end[-1] == '\n' || end[-1] == ' ' || end[-1] == '\t'))
        *--end = 0;
}

static void write_default_config(void)
{
    u8 raw[16];
    randomGet(raw, sizeof raw);
    for (int i = 0; i < 16; i++)
        sprintf(&g_config.token[i * 2], "%02x", raw[i]);

    mkdir("sdmc:/config", 0777);
    mkdir("sdmc:/config/sys-nxctl", 0777);
    FILE* f = fopen(NXCTL_CONFIG, "w");
    if (!f)
        return;
    fprintf(f, "; sys-nxctl config, read at boot\n");
    fprintf(f, "; clients have to send `auth <token>` first. leave it empty to turn auth off (not recommended)\n");
    fprintf(f, "token=%s\n", g_config.token);
    fprintf(f, "port=%u\n", g_config.port);
    fclose(f);
}

void config_init(void)
{
    mutexInit(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++)
        clients[i].fd = -1;

    FILE* f = fopen(NXCTL_CONFIG, "r");
    if (!f) {
        write_default_config();
        return;
    }

    char line[160];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == ';' || line[0] == '#')
            continue;
        trim(line);
        if (!strncmp(line, "token=", 6))
            snprintf(g_config.token, sizeof g_config.token, "%.64s", line + 6);
        else if (!strncmp(line, "port=", 5)) {
            long p = strtol(line + 5, NULL, 10);
            if (p > 0 && p < 65536)
                g_config.port = (u16)p;
        }
    }
    fclose(f);
}

Client* client_add(int fd)
{
    mutexLock(&clients_mutex);
    Client* c = NULL;
    for (int i = 0; i < MAX_CLIENTS && !c; i++)
        if (clients[i].fd == -1)
            c = &clients[i];
    if (c) {
        char* buf = c->buf ? c->buf : malloc(MAX_LINE_LENGTH);
        if (!buf) {
            c = NULL;
        } else {
            memset(c, 0, sizeof *c);
            c->fd = fd;
            c->id = next_id++;
            c->buf = buf;
            c->authed = g_config.token[0] == 0;
        }
    }
    mutexUnlock(&clients_mutex);
    return c;
}

void client_remove(Client* c)
{
    mutexLock(&clients_mutex);
    c->fd = -1; // keep buf around for the next client
    mutexUnlock(&clients_mutex);
}

Client* client_by_fd(int fd)
{
    for (int i = 0; i < MAX_CLIENTS; i++)
        if (clients[i].fd == fd)
            return &clients[i];
    return NULL;
}

bool client_wants_async(u32 id, int* fd_out)
{
    bool ok = false;
    mutexLock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd != -1 && clients[i].id == id) {
            ok = !clients[i].framed;
            *fd_out = clients[i].fd;
        }
    }
    mutexUnlock(&clients_mutex);
    return ok;
}

int client_fill_pollfds(struct pollfd* out)
{
    int n = 0;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd != -1) {
            out[n].fd = clients[i].fd;
            out[n].events = POLLIN;
            out[n].revents = 0;
            n++;
        }
    }
    return n;
}

void cmd_fail(const char* fmt, ...)
{
    if (cmd_err[0])
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd_err, sizeof cmd_err, fmt, ap);
    va_end(ap);
}

bool cmd_failed(void) { return cmd_err[0] != 0; }

void no_game(void)
{
    cmd_fail("no game running");
    if (!g_cur_framed)
        printf("\n");
}

static const char* const known_commands[] = {
    "peek", "peekMulti", "peekAbsolute", "peekAbsoluteMulti", "peekMain", "peekMainMulti",
    "poke", "pokeAbsolute", "pokeMain", "click", "clickSeq", "clickCancel", "press", "release",
    "setStick", "detachController", "game", "configure", "getTitleID", "getTitleVersion",
    "getSystemLanguage", "getMainNsoBase", "getBuildID", "getHeapBase", "isProgramRunning",
    "pixelPeek", "getVersion", "pointer", "pointerAll", "pointerRelative", "pointerPeek",
    "pointerPeekMulti", "pointerPoke", "freeze", "unFreeze", "freezeCount", "freezeClear",
    "freezePause", "freezeUnpause", "touch", "touchHold", "touchDraw", "touchCancel", "key",
    "keyMod", "keyMulti", "screenOff", "screenOn", "charge", "fdCount",
};

static bool is_known(const char* name)
{
    for (size_t i = 0; i < sizeof known_commands / sizeof *known_commands; i++)
        if (!strcmp(known_commands[i], name))
            return true;
    return false;
}

// compare the whole thing so timing doesn't leak how much of the token matched
static bool token_matches(const char* given)
{
    size_t a = strlen(given), b = strlen(g_config.token);
    unsigned char diff = a != b;
    for (size_t i = 0; i < b; i++)
        diff |= (unsigned char)g_config.token[i] ^ (unsigned char)(i < a ? given[i] : 0);
    return diff == 0;
}

static void reply(Client* c, const char* s)
{
    send(c->fd, s, strlen(s), MSG_NOSIGNAL);
}

// first word of the line, without touching it
static void first_word(const char* line, char* out, size_t n)
{
    while (*line == ' ')
        line++;
    size_t i = 0;
    while (line[i] && line[i] != ' ' && line[i] != '\r' && i + 1 < n) {
        out[i] = line[i];
        i++;
    }
    out[i] = 0;
}

void run_line(Client* c, char* line, int (*argmain)(int, char**))
{
    char cmd[32];
    first_word(line, cmd, sizeof cmd);
    if (!cmd[0])
        return;

    if (!strcmp(cmd, "auth")) {
        const char* given = line + strspn(line, " ") + 4;
        given += strspn(given, " ");
        char tok[80];
        snprintf(tok, sizeof tok, "%s", given);
        trim(tok);
        if (!g_config.token[0] || token_matches(tok)) {
            c->authed = true;
            c->auth_fails = 0;
            reply(c, "ok\n");
        } else {
            c->auth_fails++;
            reply(c, "err bad token\n");
        }
        return;
    }

    if (!c->authed) {
        // legacy clients get one line back either way, so this doesn't desync them
        reply(c, "err auth required\n");
        return;
    }

    if (!strcmp(cmd, "framing")) {
        char* arg = strchr(line, ' ');
        c->framed = arg && atoi(arg + 1) != 0;
        reply(c, "ok\n");
        return;
    }
    if (!strcmp(cmd, "nxctlVersion")) {
        reply(c, NXCTL_VERSION "\n");
        if (c->framed)
            reply(c, "ok\n");
        return;
    }

    cmd_err[0] = 0;
    if (!is_known(cmd)) {
        cmd_fail("unknown command %s", cmd);
    } else {
        fflush(stdout);
        dup2(c->fd, STDOUT_FILENO);
        parseArgs(line, argmain);
        fflush(stdout);
    }

    if (c->framed) {
        char out[200];
        if (cmd_failed())
            snprintf(out, sizeof out, "err %s\n", cmd_err);
        else
            snprintf(out, sizeof out, "ok\n");
        reply(c, out);
    }
}
