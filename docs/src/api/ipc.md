# Unix control IPC

The system socket is `/run/keypass/control.sock`, a Unix `SOCK_SEQPACKET`
socket. Parent directory and socket permissions limit access to root,
the service user, and authorized control-group members. The daemon validates
Linux peer credentials. It does not accept network connections.

Send one UTF-8/ASCII command packet per connection, starting with `KP1 `.
Commands are listed in the [CLI reference](../user-guide/cli.md). Replies
begin with `OK ` or `ERR ` and contain command-specific data. Control requests
may not include CR, LF or NUL. The protocol caps a request below 1024 bytes and
a reply at 65535 bytes. The daemon closes the peer after replying.
