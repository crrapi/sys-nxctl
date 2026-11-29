# sys-nxctl

Remote control for a Nintendo Switch over the network. Its a copy of [sys-botbase](https://github.com/olliz0r/sys-botbase) (2.5 plus the HOS 22 fix from [PR #111](https://github.com/olliz0r/sys-botbase/pull/111)) that I'm turning into my own thing, starting w/ the stuff that kept biting me when driving it from scripts. Eventually I want it to cover most of the system so tools like [botbase-cli](https://github.com/crrapi/botbase-cli) (and Claude) can do a lot more on the console.

It speaks the same line protocol on port 6000 as sys-botbase so existing clients should just work, they just have to send `auth` first if you set a token.

## whats changed

There's auth now. Every client has to send `auth <token>` before anything else, and the token defaults to your console's serial number, the one on the sticker. That works with blank prodinfo too, it reads the real serial off the name of Atmosphère's prodinfo backup in `/atmosphere/automatic_backups`. If it cant find one you get a random token instead. Either way it ends up in `/config/sys-nxctl/config.ini` on first boot, change it to whatever or leave `token=` empty to turn auth off.

3 wrong tries and you get kicked, and every 5 wrong tries in total (across all connections) locks auth for a bit, starting at 30s and doubling up to about an hour.

`framing 1` makes every command finish with `ok` or `err <reason>`. sys-botbase doesnt answer writes at all, so there's no way to tell if a click went through or when it was done.

Other fixes:

- unknown button names are an error. sys-botbase pressed A for anything it didn't recognise, so `click PLSU` pressed A
- the clickSeq strtok bug (issue #93) is fixed and sequences get checked before they run. Its `done` line also goes back to whoever sent it now, not the last client that talked
- lines that are too long get dropped instead of overflowing the buffer, and a client sending half a line cant stall everyone else
- a missing service doesn't fatal the console at boot (or on `charge`, `screenOff` etc) anymore, the command just errors
- memory commands tell you why they failed. either no game is running or something else has the debugger, usually the cheat engine

Wrong argument counts error out too instead of silently doing nothing. All the commands are in [docs/commands.md](docs/commands.md).

## install

Grab the zip from the latest build in Actions (or build it) and extract it to the root of your SD card. Turn sys-botbase off first since both want port 6000, just delete `atmosphere/contents/430000000000000B/flags/boot2.flag`. Reboot and connect w/ your serial as the token.

Its early and I havent run it on real hardware yet, so keep sys-botbase around in case.

## building

Needs devkitPro w/ switch-dev.

```sh
make        # sysmodule/sys-nxctl.nsp
make dist   # out/sys-nxctl.zip
```

## todo

- TLS. the token keeps randoms out but everything is still plaintext
- an HTTP API next to the line protocol, w/ screenshots as actual jpgs instead of hex
- more system stuff like launching/closing titles, process list, power, volume, SD files
- auth + framing in botbase-cli

## license

GPL-3.0 same as sys-botbase. The original code is by olliz0r and the sys-botbase contributors, my changes are on top of that.
