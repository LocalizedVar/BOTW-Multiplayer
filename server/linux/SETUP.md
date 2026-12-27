# The server on a Linux machine

From Windows, with the `ssh` and `scp` that Windows brings. The machine needs systemd and glibc 2.28 or later: Debian 10, Ubuntu 20.04, RHEL/Rocky 8 and all after them. Alpine doesn't work.

Everywhere below, `USER` is your login on the machine and `VM_IP` its address, such as `203.0.113.10`. With a key file, write `ssh -i C:\path\to\key` and `scp -i C:\path\to\key`.
If ssh then says `UNPROTECTED PRIVATE KEY FILE`: `icacls C:\path\to\key /inheritance:r /grant:r "$($env:USERNAME):R"`.

## 1. Which package

In PowerShell on the PC:

```powershell
ssh USER@VM_IP uname -m
```

`x86_64`: take `BOTW-Multiplayer-Server-linux-x86_64.tar.gz`. `aarch64`: take `BOTW-Multiplayer-Server-linux-arm64.tar.gz`.
Both are in `build\` after `py -3.12 -I build.py linux`.

## 2. Copy it over

```powershell
cd C:\BOTW-Multiplayer
scp build\BOTW-Multiplayer-Server-linux-x86_64.tar.gz USER@VM_IP:
ssh USER@VM_IP
```

The `:` at the end belongs there: it means your home folder on the machine. From here on, everything is typed **on the machine**, until it says otherwise.

## 3. Install

```bash
sudo useradd --system --shell /usr/sbin/nologin botw
sudo tar -xzf ~/BOTW-Multiplayer-Server-linux-*.tar.gz -C /opt
sudo chown -R botw:botw /opt/botw-server
sudo cp /opt/botw-server/botw-server.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now botw-server
```

The server runs as a user of its own, which can do nothing else, and starts with the machine.

## 4. Let others in

The first start has made `server.cfg`, in which only the machine itself can join. Open it:

```bash
sudo nano /opt/botw-server/server.cfg
```

-   `Address = 0.0.0.0`: **without this nobody can join from outside.**
-   `AllowClientSaves = false`: the server keeps the saves, and each name has a password. With `true` there are no passwords at all.

Ctrl+O, Enter, Ctrl+X. Then:

```bash
sudo systemctl restart botw-server
sudo systemctl status botw-server --no-pager
```

It has to say `active (running)` and `is listening on 0.0.0.0:26190`.

## 5. Open the port

TCP 26190, in **two** places:

1.  At the hoster (AWS, Google, Azure, Oracle, Hetzner ...): in the web console, "security group" or "firewall", allow incoming TCP 26190. For a VM at home: give it a
    network card in "bridged" mode, and for players from outside forward TCP 26190 in the router to it.
2.  On the machine, if it has a firewall:

```bash
sudo ufw allow 26190/tcp                                                            # Ubuntu, Debian, if ufw is in use
sudo firewall-cmd --permanent --add-port=26190/tcp && sudo firewall-cmd --reload    # RHEL, Rocky, Fedora
```

Oracle's Ubuntu images have rules of their own instead: `sudo iptables -I INPUT -p tcp --dport 26190 -j ACCEPT`, and `sudo netfilter-persistent save` to keep it.

Try it in PowerShell **on the PC**. `TcpTestSucceeded` has to be `True`:

```powershell
Test-NetConnection VM_IP -Port 26190
```

**Who can reach the port can join**, and choose any name nobody has yet; there is no password for the server as a whole. To let in only your friends, allow the port at the hoster only from their addresses.

**Nothing is encrypted.** The password itself is never sent, but whoever can listen on the way, for example in the same open Wi-Fi, reads all else, can try out passwords against
a login they have heard, and can log in as a player whose first and a later login they have heard. Against that, and to keep strangers out as well, put the server and the players into a
VPN such as WireGuard or Tailscale, use the server's address in it, and don't open the port to the internet at all. In any case choose a password that is used nowhere else.

## 6. Join

In the game: the number `VM_IP` as address (a name such as `play.example.com` doesn't work), port 26190. Mod and server must be of the same version.

## Everyday

| | |
|---|---|
| What it says, live | `sudo journalctl -u botw-server -f` |
| Stop, start, restart | `sudo systemctl stop botw-server`, `start`, `restart` |
| Settings | `sudo nano /opt/botw-server/server.cfg`, then restart |
| Forget the opened chests | stop, `sudo rm /opt/botw-server/chests.txt`, start |
| Forget the shared shrines and towers | stop, `sudo rm /opt/botw-server/found.txt`, start |

**Backup.** On the machine:

```bash
sudo tar -czf - -C /opt botw-server > ~/botw-backup.tar.gz
```

then on the PC: `scp USER@VM_IP:botw-backup.tar.gz .`

**A new version.** Copy the new package over as in step 2, then:

```bash
sudo systemctl stop botw-server
sudo tar -xzf ~/BOTW-Multiplayer-Server-linux-*.tar.gz -C /opt
sudo chown -R botw:botw /opt/botw-server
sudo systemctl start botw-server
```

Settings, saves, chests and what was found stay: they are not in the package. New settings are added to `server.cfg` at the first start. The players need the mod of the same version.

**Take over the saves of the server on the PC.** Stop both servers. On the PC:

```powershell
cd C:\BOTW-Multiplayer\build\server
scp -r players USER@VM_IP:
scp chests.txt USER@VM_IP:          # only if there is one
scp found.txt USER@VM_IP:           # likewise: the shared shrines and towers
```

On the machine:

```bash
sudo cp -r ~/players /opt/botw-server/
[ -f ~/chests.txt ] && sudo cp ~/chests.txt /opt/botw-server/
[ -f ~/found.txt ] && sudo cp ~/found.txt /opt/botw-server/
sudo chown -R botw:botw /opt/botw-server
sudo systemctl start botw-server
```

## If it doesn't work

| | |
|---|---|
| `cannot execute binary file` | The package for the other kind of machine, see step 1 |
| `GLIBC_2.28 not found` | The system is too old |
| `Can't start: port 26190 is taken` | It runs already, or something else does: `sudo ss -ltnp \| grep 26190` |
| Runs, but `TcpTestSucceeded : False` | `Address` is still 127.0.0.1 (step 4), or a firewall is in the way (step 5; it is mostly the hoster's) |
| Says it is `active`, but not what it does | `sudo journalctl -u botw-server -n 50 --no-pager` |

An addon for the server has to be built for Linux, too: `.so` in place of `.dll`.
