// stuff added on top of sys-botbase. per client state, auth, framed replies, errors
#pragma once

#include <stdbool.h>
#include <switch.h>
#include <poll.h>

#include "util.h"

#define NXCTL_VERSION   "0.1.0"
#define NXCTL_CONFIG    "sdmc:/config/sys-nxctl/config.ini"
#define MAX_CLIENTS     8
#define MAX_AUTH_FAILS  3

typedef struct {
    int fd;          // -1 = free slot
    u32 id;          // bumps on every accept, so a stale id never matches a new client
    char* buf;       // partial line, MAX_LINE_LENGTH
    int len;
    bool overflow;   // dropping bytes until the next newline
    bool authed;
    bool framed;     // every command ends with "ok" or "err <reason>"
    int auth_fails;
} Client;

typedef struct {
    char token[65];  // empty = no auth
    u16 port;
} NxctlConfig;

extern NxctlConfig g_config;
extern u32 g_cur_client_id;  // client whose command is running right now
extern bool g_cur_framed;

// reads the config, or writes one w/ a random token on first boot
void config_init(void);

Client* client_add(int fd);
void client_remove(Client* c);
Client* client_by_fd(int fd);
// true if the client with this id is still connected and not framed
bool client_wants_async(u32 id, int* fd_out);
// writes a pollfd for every connected client, returns how many
int client_fill_pollfds(struct pollfd* out);

// why the current command failed. first call wins
void cmd_fail(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
bool cmd_failed(void);
// no game is running. legacy clients still get the empty line they expect
void no_game(void);

// runs one full line from c. auth/framing/nxctlVersion are handled here,
// everything else goes to the old sys-botbase argmain
void run_line(Client* c, char* line, int (*argmain)(int, char**));
