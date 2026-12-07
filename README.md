![Ergo logo](docs/logo.png)

Ergo (formerly known as Oragono) is a modern IRC server written in Go. Its core design principles are:

* Being simple to set up and use
* Combining the features of an ircd, a services framework, and a bouncer (integrated account management, history storage, and bouncer functionality)
* Bleeding-edge [IRCv3 support](https://ircv3.net/software/servers.html), suitable for use as an IRCv3 reference implementation
* High customizability via a rehashable (i.e., reloadable at runtime) YAML config

For more detailed information on Ergo's functionality, see:

* [USERGUIDE.md, the guide for end users](https://github.com/ergochat/ergo/blob/stable/docs/USERGUIDE.md)
* [MANUAL.md, the operator manual](https://github.com/ergochat/ergo/blob/stable/docs/MANUAL.md)

If you want to take a look at a running Ergo instance or test some client code, feel free to play with [testnet.ergo.chat](https://testnet.ergo.chat/) (TLS on port 6697 or plaintext on port 6667).

Ergo is a fork of the [Ergonomadic](https://github.com/jlatt/ergonomadic) IRC daemon <3

---


## Features

* integrated services: NickServ for user accounts, ChanServ for channel registration, and HostServ for vanity hosts
* bouncer-like features: storing and replaying history, allowing multiple clients to use the same nickname
* native TLS/SSL support, including support for client certificates
* [IRCv3 support](https://ircv3.net/software/servers.html)
* [yaml](https://yaml.org/) configuration
* updating server config and TLS certificates on-the-fly (rehashing)
* SASL authentication
* [LDAP support](https://github.com/ergochat/ergo-ldap)
* supports [multiple languages](https://crowdin.com/project/ergochat) (you can also set a default language for your network)
* optional support for UTF-8 nick and channel names with RFC 8265 (PRECIS)
* advanced security and privacy features (support for requiring SASL for all logins, cloaking IPs, and running as a Tor hidden service)
* an extensible privilege system for IRC operators
* ident lookups for usernames
* automated client connection limits
* passwords stored with [bcrypt](https://godoc.org/golang.org/x/crypto)
* `UBAN`, a unified ban system that can target IPs, networks, masks, and registered accounts (`KLINE` and `DLINE` are also supported)
* a focus on developing with [specifications](https://ergo.chat/specs.html)


## Quick start guide

Download the latest release from this page: https://github.com/ergochat/ergo/releases/latest

Extract it into a folder, then run the following commands:

```sh
cp default.yaml ircd.yaml
vim ircd.yaml  # modify the config file to your liking
./ergo mkcerts
./ergo run     # server should be ready to go!
```

**Note:** See the [productionizing guide in our manual](https://github.com/ergochat/ergo/blob/stable/docs/MANUAL.md#productionizing-with-systemd) for recommendations on how to run a production network, including obtaining valid TLS certificates.

### Platform Packages

Some platforms/distros also have Ergo packages maintained for them:

* Arch Linux [AUR](https://aur.archlinux.org/packages/ergochat/) - Maintained by [Jason Papakostas (@vith)](https://github.com/vith).
* [Gentoo Linux](https://packages.gentoo.org/packages/net-irc/ergo) - Maintained by [Sam James (@thesamesam)](https://github.com/thesamesam).

### Using Docker

A Dockerfile and example docker-compose recipe are available in the `distrib/docker` directory. Ergo is automatically published
to the GitHub Container Registry at [ghcr.io/ergochat/ergo](https://ghcr.io/ergochat/ergo). For more information, see the distrib/docker
[README file](https://github.com/ergochat/ergo/blob/master/distrib/docker/README.md).

### From Source

You can also clone this repository and build from source. A quick start guide:

1. Obtain an [up-to-date distribution of the Go language for your OS and architecture](https://golang.org/dl/). Check the output of `go version` to ensure it was installed correctly.
1. Clone the repository.
1. `git checkout stable`
1. `make`
1. You should now have a binary named `ergo` in the working directory.

Ergo vendors all its dependencies, so you will not need to fetch any dependencies remotely. For more information, including on build customization, see [docs/BUILD.md](https://github.com/ergochat/ergo/blob/stable/docs/BUILD.md).

For information on contributing to Ergo, see [DEVELOPING.md](https://github.com/ergochat/ergo/blob/master/DEVELOPING.md).

## Configuration

The default config file [`default.yaml`](default.yaml) helps walk you through what each option means and changes.

You can use the `--conf` parameter when launching Ergo to control where it looks for the config file. For instance: `ergo run --conf /path/to/ircd.yaml`. The configuration file also stores where the log, database, certificate, and other files are opened. Normally, all these files use relative paths, but you can change them to be absolute (such as `/var/log/ircd.log`) when running Ergo as a service.

### Logs

By default, logs go to stderr only. They can be configured to go to a file, or you can use systemd to direct the stderr to the system journal (see the manual for details). The configuration format of logs is designed to be easily pluggable, and is inspired by the logging config provided by InspIRCd.

### Passwords

Passwords (for both `PASS` and oper logins) are stored using bcrypt. To generate encrypted strings for use in the config, use the `genpasswd` subcommand as such:

```sh
ergo genpasswd
```

With this, you receive a blob of text which you can plug into your configuration file.

### Nickname and channel registration

Ergo relies heavily on user accounts to enable its distinctive features (such as allowing multiple clients per nickname). As a user, you can register your current nickname as an account using `/msg NickServ register <password>`. Once you have done so, you should [enable SASL in your clients](https://libera.chat/guides/sasl), ensuring that you will be automatically logged into your account on each connection. This will prevent [problems claiming your registered nickname](https://github.com/ergochat/ergo/blob/master/docs/MANUAL.md#nick-equals-account).

Once you have registered your nickname, you can use it to register channels:

1. Join the channel with `/join #channel`
2. Register the channel with `/CS REGISTER #channel`

After this, your channel will remember the fact that you're the owner, the topic, and any modes set on it!


## Editing your own channel messages (`ergo.chat/message-edit`)

Ergo includes the vendor extension `ergo.chat/message-edit`, which lets a
logged-in account edit ordinary single-line `PRIVMSG` messages it previously
sent to a channel. The extension is negotiated together with the standard
`message-tags` capability:

```irc
CAP REQ :message-tags ergo.chat/message-edit
```

Once both capabilities are acknowledged, send:

```irc
MSGEDIT <#channel> <msgid> <expected-revision> :<new-text>
```

* The original message has revision `0`. Each successful edit increments the
  revision by one, so the first edit uses `<expected-revision> 0`, the next
  uses `1`, and so on. The `<msgid>` is the original message id (from the
  `msgid` tag of the live message or of CHATHISTORY/join replay); it never
  changes.
* Only messages still present in channel history (in-memory ring history or
  SQLite persistent history), sent by the currently logged-in account, and of
  type ordinary single-line `PRIVMSG` are editable. Private messages,
  `NOTICE`, `TAGMSG`, multiline messages and status-prefixed targets such as
  `@#channel` are not extended. The editor must still be joined to the channel
  and allowed to speak (channel modes such as `+m`, mutes and `+M` apply).
* The new body must be non-empty, must not be a CTCP message, and must pass
  the same 512-byte relay line-length check as a normal `PRIVMSG`.
* The edit replaces only the body in place: the original `msgid`, send time
  (`time` tag), author/account, history position and other original tags are
  preserved; no delete-and-reinsert timeline record is created. Legacy SQLite
  rows without edit fields are read as revision `0`, and committed bodies and
  revisions survive server restarts. MySQL and PostgreSQL history backends
  return `UNSUPPORTED_STORAGE`.

On success, the server sends exactly one event to every session in the
channel that negotiated `ergo.chat/message-edit` — including the originating
session, regardless of the `echo-message` setting:

```irc
:alice!alice@127.0.0.1 MSGEDIT #channel <msgid> <new-revision> :<new-text>
```

Sessions that did not negotiate the edit capability receive no edit event
and are never sent a duplicate `PRIVMSG`. Edit-capable sessions also see the
`ergo.chat/revision` tag (the current revision) and the
`ergo.chat/edited-at` tag (UTC RFC3339Nano time of the last successful edit)
on the `MSGEDIT` event and on CHATHISTORY/join-replay copies of edited
messages; unedited messages carry neither tag.

Failures use the unified reply form:

```irc
FAIL MSGEDIT <code> <#channel> <msgid> :<description>
```

| Code | Meaning |
| --- | --- |
| `CAP_REQUIRED` | `ergo.chat/message-edit` and/or `message-tags` was not negotiated on the session. |
| `INVALID_PARAMS` | Wrong number/shape of parameters, bad revision integer, empty or CTCP body, overlong text, or a non-plain-channel target. |
| `FORBIDDEN` | Not logged in, not the sender of the message, no longer on the channel, or not allowed to speak. |
| `UNKNOWN_MSGID` | The message id does not exist in history, or the record was redacted, expired or evicted from the ring buffer. |
| `REVISION_MISMATCH` | The supplied `<expected-revision>` is stale. The description includes the server's current revision; retry the command with that revision. |
| `STORAGE_ERROR` | The history backend failed to commit the edit; nothing is broadcast and the revision is unchanged. |
| `UNSUPPORTED_STORAGE` | The configured persistent backend (MySQL/PostgreSQL) does not support in-place editing. |

### Revision conflicts and concurrent edits

Revisions are compared atomically against the stored record, so two sessions
(or two connections of the same account) issuing the same
`<expected-revision>` concurrently have exactly one winner: the first
commits the new revision and broadcasts the `MSGEDIT` event; the loser gets
`FAIL MSGEDIT REVISION_MISMATCH ...` whose description contains the current
revision, and its attempt neither modifies history nor broadcasts. Clients
should treat `REVISION_MISMATCH` as an optimistic-concurrency conflict: read
the current revision from the failure description (or from the latest
`ergo.chat/revision` tag / `MSGEDIT` event), merge or replace the intended
text, and resend with the new expected revision. Successful edit commits are
serialized per channel and ordered with `REDACT`: a session supporting both
extensions can never see a redaction followed by a late edit of the same
message, and redacted, expired or ring-evicted records cannot be revived by
an edit.

The command is also documented in-server via `HELP MSGEDIT`.


# Credits

* Jeremy Latt (2012-2014)
* Edmund Huber (2014-2015)
* Daniel Oaks (2016-present)
* Shivaram Lingamneni (2017-present)
* [Many other contributors and friends of the project <3](https://github.com/ergochat/ergo/blob/master/CHANGELOG.md)
