# ft_irc — IRC Server in C++98

A TCP-based IRC server built from scratch in **C++98**, using **non-blocking sockets** and **`poll()`** to handle multiple clients in a single event loop.

This project explores network programming, message parsing, connection management, and the design of a text-based communication server.

## Demo

<!--
Once you have recorded a demo, place it at assets/ft-irc-demo.gif
and replace this comment with:

![Two clients chatting through the IRC server](assets/ft-irc-demo.gif)
-->

## Features

- **Non-blocking TCP networking:** listening and client sockets use non-blocking I/O, with `poll()` monitoring read/write events.
- **Multiple simultaneous clients:** each connection maintains its own state and input/output buffers.
- **User registration:** password verification and registration through `PASS`, `NICK`, and `USER`.
- **IRC message parsing:** command names, parameters, and trailing text are extracted from incoming lines.
- **Channel management:** users can create, join, leave, and list IRC channels.
- **Messaging:** private messages and messages broadcast to channel members.
- **Channel moderation:** invitations, operator permissions, kicks, topics, and channel modes.
- **Protocol responses:** standard-style IRC numeric replies and basic error handling.

### Implemented commands

| Command | Purpose |
| --- | --- |
| `PASS`, `NICK`, `USER` | Authenticate and register a client |
| `PING`, `QUIT` | Keepalive response and disconnect |
| `JOIN`, `PART`, `NAMES` | Join, leave, and list channel members |
| `PRIVMSG` | Send direct or channel messages |
| `TOPIC` | View or update a channel topic |
| `KICK`, `INVITE` | Moderate channel membership |
| `MODE` | Configure channel permissions and settings |
| `CAP` | Basic capability-negotiation responses |

### Channel modes

| Mode | Meaning |
| --- | --- |
| `+i` | Invite-only channel |
| `+t` | Only operators can change the topic |
| `+k` | Require a channel key |
| `+l` | Limit the number of members |
| `+o` | Grant or revoke channel operator status |

## Technical highlights

### Event-driven I/O

The server uses `poll()` to monitor the listening socket and active client connections. Incoming bytes are accumulated in per-client buffers; complete IRC lines are parsed and dispatched to command handlers. Outgoing messages are queued in per-client buffers and sent when sockets become writable.

```text
TCP connection
     |
     v
Non-blocking socket + poll()
     |
     v
Per-client input buffer
     |
     v
IRC message parser
     |
     v
Command dispatcher
     |
     +--> User / channel state
     |
     v
Per-client output buffers
     |
     v
TCP responses
```

### Code organization

```text
.
├── include/
│   ├── Channel.hpp
│   ├── Client.hpp
│   ├── Message.hpp
│   ├── Server.hpp
│   └── Utils.hpp
├── src/
│   ├── Channel.cpp
│   ├── Client.cpp
│   ├── Message.cpp
│   ├── Server.cpp
│   └── Utils.cpp
├── main.cpp
└── Makefile
```

- **`Server`** — socket setup, event loop, client lifecycle, command handling, and IRC replies.
- **`Client`** — connection identity, registration status, buffers, and channel memberships.
- **`Channel`** — members, operators, invitations, topic, and channel modes.
- **`Message`** — parsing raw IRC messages into commands and parameters.
- **`Utils`** — string and nickname-validation helpers.

## Getting started

### Requirements

- A Unix-like environment with POSIX sockets and `poll()` (tested on Linux)
- A C++ compiler supporting C++98
- `make`

### Build

```bash
make
```

The Makefile compiles the project with `-Wall -Wextra -Werror -std=c++98` and produces the `ircserv` executable.

### Run

```bash
./ircserv 6667 mypassword
```

Usage:

```text
./ircserv <port> <password>
```

### Try it with two clients

With the server running, open a terminal and connect using an IRC client or `nc` (netcat):

```bash
nc 127.0.0.1 6667
```

Enter the following IRC commands, one line at a time:

```text
PASS mypassword
NICK alice
USER alice 0 * :Alice Example
JOIN #demo
```

In a second terminal, connect with `nc 127.0.0.1 6667` and enter:

```text
PASS mypassword
NICK bob
USER bob 0 * :Bob Example
JOIN #demo
PRIVMSG #demo :Hello from Bob!
```

Alice should receive Bob's message. You can also try:

```text
TOPIC #demo :Welcome to our channel
MODE #demo +i
NAMES #demo
```

The first member of a newly created channel becomes its operator.

### Clean up

```bash
make clean   # Remove object files
make fclean  # Remove object files and executable
make re      # Rebuild from scratch
```

## Scope and limitations

This is an educational implementation of a subset of the IRC protocol, **not a production-ready IRC service**. It includes basic capability-negotiation handling but does not implement a complete IRCv3 capability system. TLS, persistent message storage, and server-to-server federation are outside the project's scope.

## Collaboration

Developed as a collaborative programming project.

<!-- Replace with real contributor links and describe only contributions you actually made.

- [@your-username](https://github.com/your-username) — [your contributions]
- [@teammate](https://github.com/teammate) — [teammate's contributions]
-->
