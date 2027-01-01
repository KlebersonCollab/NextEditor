# The server of a team

How to put the server of [the network of a team](specs/team-network.md) on a Linux computer. It runs two programs:

- `nextdoor`, the **door**: it keeps the list of members, holds the knocks of new members and tells the relay who may connect.
- `iroh-relay`, the **relay**: it passes on the connection between two PCs whose modems let nothing direct through. The makers of [iroh](https://github.com/n0-computer/iroh) write it.

The server holds no asset. What passes it is encrypted between the two PCs.

**Not tried yet:**

- The Linux programs are not built yet. Nobody built `nextdoor` or installed `iroh-relay` on Linux for this.
- The users, the certificate, the systemd files and the commands here were not tried on a true server.
- The settings were read in the source (`iroh-relay` 1.7.0 and `link/nextdoor/`). The relay was never started with them.
- A `(?)` marks one more thing to look at on the spot.

`relay.example.com`, the e-mail and every key here are invented. Put your own.

## What you need

- A Linux server with systemd, and a user who can use `sudo`.
- A public address, and a name in a domain that points to it (`relay.example.com`).
- These ports open, in the firewall of the server and in the one of its provider:

| Port | For |
|------|-----|
| TCP 80 | certbot, when it gets or renews the certificate. Nothing of ours listens there |
| TCP 443 | The relay |
| TCP 8443 | The door |
| UDP 7842 | The relay tells a PC its public address, which helps to go through the modem |

These stay **closed**: TCP 8444 (the relay asks the door there), TCP 8080 (the plain HTTP of the relay) and TCP 9090 (numbers of the relay). All three listen only on `127.0.0.1`.

The relay counts each byte twice in the traffic of the server: once in and once out.

## 1. The programs

On the server, with [rustup](https://rustup.rs) and a C compiler (`build-essential` on Debian and Ubuntu), and a copy of the folder `link/` of NextEditor (?):

```sh
cd link
cargo build --release --locked -p nextdoor
cargo install iroh-relay --version 1.7.0 --locked --features server --root "$HOME/relay"
sudo install -m 755 target/release/nextdoor "$HOME/relay/bin/iroh-relay" /usr/local/bin/
```

The version of `iroh-relay` is the one of the iroh that the PCs have.

## 2. Users and folders

Each program has its own user, without a password, a shell or a home.

```sh
sudo useradd --system --user-group --no-create-home --shell /usr/sbin/nologin nextdoor
sudo useradd --system --user-group --no-create-home --shell /usr/sbin/nologin iroh-relay
sudo install -d -m 755 /etc/next-team
sudo install -d -m 700 -o nextdoor -g nextdoor /var/lib/nextdoor
```

## 3. The settings

`/etc/next-team/door.toml`:

```toml
listen = "[::]:8443"
certificate = "/etc/next-team/tls-nextdoor/cert.pem"
key = "/etc/next-team/tls-nextdoor/key.pem"
store = "/var/lib/nextdoor"
relay_asks = "127.0.0.1:8444"
```

`[::]` takes IPv4 too on a usual Linux (?). The door refuses a name that it does not know, and `relay_asks` on another address than this computer.

`/etc/next-team/relay.toml`:

```toml
# certbot needs port 80, so the plain HTTP of the relay stays on this computer.
http_bind_addr = "127.0.0.1:8080"
enable_quic_addr_discovery = true
metrics_bind_addr = "127.0.0.1:9090"
# The door says who may connect.
access.http.url = "http://127.0.0.1:8444/relay"

[tls]
# Without these two lines the relay takes the address of http_bind_addr, and nobody outside reaches it.
https_bind_addr = "[::]:443"
quic_bind_addr = "[::]:7842"
hostname = "relay.example.com"
# Reads the two files again once a day.
cert_mode = "Reloading"
manual_cert_path = "/etc/next-team/tls-iroh-relay/cert.pem"
manual_key_path = "/etc/next-team/tls-iroh-relay/key.pem"

# What one PC sends through the relay: 2 MB/s.
[limits.client.rx]
bytes_per_second = 2000000
```

Take care with this file. In `iroh-relay` 1.7.0:

- When the file of `--config-path` is not there, the relay starts with its own settings, **and lets everybody in**.
- A name that is written wrong is not refused. It is ignored, so a typing error in `access` can also let everybody in.

Both files have no secret: `sudo chmod 644 /etc/next-team/*.toml`.

The relay does not answer the check for a captive portal on the public port 80 with these settings. We do not know if a PC misses it (?).

## 4. The certificate

Both programs use one certificate, from Let's Encrypt by certbot. Each gets its own copy, which only its user reads.

The script that copies it, `/etc/letsencrypt/renewal-hooks/deploy/next-team`:

```sh
#!/bin/sh
set -eu
live=/etc/letsencrypt/live/relay.example.com
for user in nextdoor iroh-relay; do
  to=/etc/next-team/tls-$user
  install -d -m 750 -o root -g "$user" "$to"
  install -m 640 -o root -g "$user" "$live/fullchain.pem" "$to/cert.new"
  install -m 640 -o root -g "$user" "$live/privkey.pem" "$to/key.new"
  mv "$to/cert.new" "$to/cert.pem"
  mv "$to/key.new" "$to/key.pem"
done
```

Install certbot with the package of your system, and then:

```sh
sudo certbot certonly --standalone -d relay.example.com -m admin@example.com --agree-tos
sudo chmod 755 /etc/letsencrypt/renewal-hooks/deploy/next-team
sudo /etc/letsencrypt/renewal-hooks/deploy/next-team
```

certbot runs the scripts of that folder after each renewal (?). The package of certbot usually renews by itself. Test it with `sudo certbot renew --dry-run`.

The door reads its files again every hour, and the relay once a day. Neither has to be started again.

## 5. The password of the server

Who makes a network needs this password. Make it **before** the first start:

```sh
sudo -u nextdoor /usr/local/bin/nextdoor --config /etc/next-team/door.toml --new-password
```

It prints `password: ....-....-....-....` once, and keeps only a hash of it. Write it in your password manager. A door that finds no password at its start makes one and prints it, and then it is in the journal.

The same command makes a new one at any time. It counts at once, and the networks that exist go on.

## 6. systemd

`/etc/systemd/system/nextdoor.service`:

```ini
[Unit]
Description=The door of the networks of teams
Wants=network-online.target
After=network-online.target
AssertPathExists=/etc/next-team/door.toml

[Service]
User=nextdoor
Group=nextdoor
ExecStart=/usr/local/bin/nextdoor --config /etc/next-team/door.toml
Restart=on-failure
RestartSec=5
UMask=0077
NoNewPrivileges=yes
CapabilityBoundingSet=
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ReadWritePaths=/var/lib/nextdoor
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX

[Install]
WantedBy=multi-user.target
```

`/etc/systemd/system/iroh-relay.service`:

```ini
[Unit]
Description=The relay of the networks of teams
Wants=network-online.target
After=network-online.target nextdoor.service
# Without its file the relay would let everybody in.
AssertPathExists=/etc/next-team/relay.toml

[Service]
User=iroh-relay
Group=iroh-relay
Environment=RUST_LOG=info
ExecStart=/usr/local/bin/iroh-relay --config-path /etc/next-team/relay.toml
Restart=on-failure
RestartSec=5
# The one right that it has: to listen on port 443.
AmbientCapabilities=CAP_NET_BIND_SERVICE
CapabilityBoundingSet=CAP_NET_BIND_SERVICE
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes

[Install]
WantedBy=multi-user.target
```

The relay asks the door only when a PC connects. So a PC that was taken out stays connected until the relay starts again. A removal that still waits for it is kept in `relay-waits` beside it, so it also holds when the door ends meanwhile. The door writes the file `restart-relay` for that, at most once in 60 seconds. Two more files do the restart.

`/etc/systemd/system/next-team-relay-restart.path`:

```ini
[Unit]
Description=Looks for the door asking to start the relay again

[Path]
PathModified=/var/lib/nextdoor/restart-relay

[Install]
WantedBy=multi-user.target
```

`/etc/systemd/system/next-team-relay-restart.service`:

```ini
[Unit]
Description=Starts the relay again after somebody was taken out

[Service]
Type=oneshot
ExecStart=/usr/bin/systemctl try-restart iroh-relay.service
```

Start all:

```sh
sudo systemctl daemon-reload
sudo systemctl enable --now nextdoor iroh-relay next-team-relay-restart.path
```

## 7. Look if it works

| Command | It should say |
|---------|---------------|
| `systemctl status nextdoor iroh-relay next-team-relay-restart.path` | All three are active |
| `journalctl -u nextdoor` | `the door listens at [::]:8443` |
| `journalctl -u iroh-relay` | No error |
| `sudo ss -lntup` | 443, 8443 and UDP 7842 on all addresses. 8080, 8444 and 9090 only on `127.0.0.1` |
| From another computer: `curl -i https://relay.example.com:8443/` | Status 405 and `{"why":"bad-ask"}`: the door and its certificate are there |
| From another computer: `curl -i https://relay.example.com/healthz` | Status 200 (?): the relay and its certificate are there |
| On the server, the command below | `false`: a key of nobody is refused |

```sh
curl -s -X POST -H "x-iroh-endpoint-id: 0000000000000000000000000000000000000000000000000000000000000000" http://127.0.0.1:8444/relay
```

That last one asks the door. **It does not show that the relay asks the door.** For that, set `RUST_LOG=info,iroh_relay=debug` in `iroh-relay.service`, start it again, connect a PC, and look for `Check relay access via HTTP POST` in its journal (?). Also connect a PC that is not a member: it must be refused.

To try the door from a PC, `link/` has a small program that speaks with it:

```sh
cargo run --release --locked -p door-talk --features client --example door-say
```

It reads one line of JSON and answers with one. With an invented key (use your own 64 random hex letters):

```json
{"do":"open","door":"https://relay.example.com:8443","key":"1111111111111111111111111111111111111111111111111111111111111111"}
{"do":"make","password":"0000-0000-0000-0000","person":"ana","name":"Ana","pc":"TEST-PC"}
```

This makes a true network, one of the 20 that the server takes. To remove it, stop the door, delete its file in `/var/lib/nextdoor/networks/` and start the door again.

## Update

1. Build or install the new programs, as in step 1.
2. `sudo systemctl restart nextdoor iroh-relay`. Everybody on the relay is away for a moment.

The door refuses a kind of change that it does not know. So update the server before the PCs. Take the version of `iroh-relay` that goes with the PCs.

## Backup

Keep a copy of `/var/lib/nextdoor` and of `/etc/next-team/*.toml`. The door may go on while you copy: each of its files is the old one or the new one. The certificate needs no copy.

The copy has the list of members with the names of persons and PCs, and the hash of the password. Keep it where only you read it.

**What an old backup means.** The door then knows an old list:

- **Who was taken out after the copy is a member again for the door and the relay,** until the door gets the missing changes back. The PCs that know the removal still refuse that key, and refuse the older list.
- Any member can bring the missing changes, because each is signed. In the editor this is not built yet. By hand it is `put` of `door-say`.
- Who entered after the copy is unknown to the door until then.
- A code that was stopped after the copy can count again, until its 7 days end.
- A network that was made after the copy is gone.
- The password is the one of the copy. Make a new one (step 5).

To put a copy back: stop the door, copy the folder back, `sudo chown -R nextdoor:nextdoor /var/lib/nextdoor`, and start the door. A broken file of a network stops the start, and the door names it.

## Take it all away

The PCs of a team then reach each other only by direct ways, and nobody can enter or be taken out.

```sh
sudo systemctl disable --now next-team-relay-restart.path iroh-relay nextdoor
sudo rm /etc/systemd/system/next-team-relay-restart.path /etc/systemd/system/next-team-relay-restart.service
sudo rm /etc/systemd/system/iroh-relay.service /etc/systemd/system/nextdoor.service
sudo systemctl daemon-reload
sudo rm /etc/letsencrypt/renewal-hooks/deploy/next-team
sudo certbot delete --cert-name relay.example.com
sudo rm -r /etc/next-team /var/lib/nextdoor
sudo rm /usr/local/bin/nextdoor /usr/local/bin/iroh-relay
sudo userdel nextdoor
sudo userdel iroh-relay
```

Then close the ports, remove the name from the domain, and delete the backups. certbot and Rust stay, unless you remove them too.
