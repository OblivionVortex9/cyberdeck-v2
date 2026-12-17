# Automatic network, VPN and connection health

Uplink summarizes this device and its reported VPN connections/devices.
Connection Health separately measures two selected paths. Raw interface
inventory refreshes every second; ICMP checks run every five seconds. VPN
discovery has its own observation time and cadence. Neither inventory nor a
link-up flag proves that a remote peer or application is reachable. No LAN
sweep, neighbor scan, broad address probe or SSH query runs.

## Uplink overview and details

The desktop shows the current device name and an address from its actual
default-route interface. It prefers usable IPv4, then usable IPv6. No default
interface, a down interface or no usable address displays Unavailable; an
unrelated tunnel's address is not substituted.

Up to six VPN entries appear below Local. These may be this computer's provider
connection, remote Tailscale peers, or active NetworkManager VPN/WireGuard
profiles. A local connection is not another physical device. This cap affects
presentation only; the complete cached inventory remains available.

**View All** opens the full VPN model, provider diagnostics and raw interfaces
inside the existing desktop surface. It starts no query or additional window.
Raw interfaces include generic TUN/VPN adapters when the OS reports them. Their
Link up/Down state stays separate from provider state. Generic TUN observations
are not promoted into duplicate Tailscale or invented VPN-device rows.

## Optional VPN providers

`LinuxVpnProvider` discovers `tailscale` in the current user's PATH and reads
`tailscale status --json` asynchronously. Tailscale supplies its local network
name, addresses and reported peers. Stable node IDs identify entries, with a
reported key fallback when an ID is absent. Self is excluded from peer rows by
node identity or matching validated addresses; names are not identity keys.
Friendly names prefer HostName, then a DNS-name label, then a neutral fallback.
No account IDs, machine names, interfaces or IP addresses are hardcoded.

Online/Offline reflects Tailscale's reported control-plane presence, using a
literal boolean `Online`. Recent traffic/`Active` is not an online test. Missing
or differently typed presence is Unknown. Backend states remain distinct:
Starting, Not running, Login required and Approval required. A fresh non-running
observation clears retained peers instead of presenting them as currently
online. Empty/null Peer data is a valid zero-peer inventory. Userspace Tailscale
needs no assumed `tailscale0` adapter.

NetworkManager collection uses system-bus Properties.Get/GetAll only. Active
VPN and WireGuard profiles are supported; WireGuard need not set the generic
`Vpn` flag. Identity uses the profile UUID or reported object path. Addresses
come only from that activated profile's own Ip4Config/Ip6Config, not from its
underlying Wi-Fi/Ethernet device. Connecting, Activated, Disconnecting,
Deactivated and Unknown are separate states. A protocol/profile is not presented
as a discovered commercial VPN company. NetworkManager has no generic remote
device-list API, so no peers are invented.

Missing CLI/service, denied access, malformed/oversized output and timeout are
capability/query failures, not observed peer Offline states. Reasons appear in
provider diagnostics. No elevation, GetSecrets, VPN state-file/private-key reads,
connect/disconnect actions or network-setting writes occur. Raw status output
is parsed in memory rather than logged or persisted.

### Timing and freshness

VPN rounds run every ten seconds with a shared two-second deadline. Tailscale
output is capped at 1 MiB, with at most 224 entries. NetworkManager discovery is
bounded to 32 active-connection candidates and explicit property/address limits.
Additional Tailscale peer omission is reported.

The provider shares NetworkMonitor's worker event loop, using asynchronous
process and D-Bus operations. Each round publishes after both optional sources
finish or time out. Round/generation guards reject late callbacks; stopping
reaps owned work. Optional failure does not block local link/outage collection.

`VpnSnapshot` has a separate sequence and observation time. `VpnModel` reconciles
stable keys incrementally and rejects duplicate identities or invalid/old
snapshots. After thirty seconds without a fresh observation, retained rows
become Unavailable and the summary reports stale data. One-second interface or
health refreshes cannot make old VPN presence fresh. In-memory inventories do
not generate account-specific repository files.

## Local inventory and probe settings

The Local target is the automatically discovered default gateway. Internet
defaults to `1.1.1.1`. Direct/point-to-point defaults can have an up interface
without a gateway; Local is unavailable while Internet can still be checked.
IPv6 default-route support is separate from IPv4 route parsing. Missing
inventory access or link-event permission is reported as a capability issue.

Settings are read from the current user's Qt INI scope:
`DesktopMonitor/DesktopMonitorV2.ini` under their configuration location
(normally `~/.config`). Startup does not write settings. Optional overrides:

```ini
[network]
internetEnabled=true
internetTarget=1.1.1.1
```

Set `internetEnabled=false` to disable Internet probes. Targets must be valid
numeric IPv4/IPv6 addresses; no command line or hostname is interpreted as a
shell command. Default gateway, interfaces and local addresses require no
per-user configuration.

The existing `ping` executable is discovered automatically. One ICMP packet
is sent per check, using bounded asynchronous subprocesses with C-locale output.
The collector parses actual transmitted/received counts and RTT, validates
them, and applies size/time limits. Missing tools, permissions or malformed
results show Unavailable/N/A, not a measured zero or fabricated packet loss.

## Reading the display

Latency measures round-trip time to the named target. Packet loss is the
percentage of actually reported ICMP transmissions without replies during
the last five minutes. Link-down periods do not add imaginary packets.
Last success is the most recent successful check, shown in local time.

| Metric | Green | Yellow | Red |
| --- | --- | --- | --- |
| Local latency | ≤20 ms | >20–100 ms | >100 ms |
| Internet latency | ≤100 ms | >100–250 ms | >250 ms |
| Packet loss | 0% | >0–5% | >5% |

These are application warning bands. A target can block ICMP while services
remain usable; these checks do not prove that DNS or every Internet service
works or fails.

Disconnects count **outage episodes during the last hour**, observed in the
current app session. A physical active-link loss or failed probe after a
successful check opens an episode. Duplicate link events, repeated failures
and brief up/down flaps during that episode do not increment it again.
Initial startup already offline does not invent historical outages.

Recovery requires two successful probes at least five seconds apart. The
display says Recovering until this completes. Once Reachable is restored,
a subsequent disconnect can count as a new episode. Brief Wi-Fi loss is
observed through kernel link notifications rather than waiting only for the
five-second probe timer. Where notifications are unavailable, the capability
limitation and polling fallback are explicit.

## Model and test boundary

Network discovery and asynchronous ping/netlink handling run in a worker
event loop, independently of hardware providers. GUI submodels reconcile
stable interface identities and retain the two health rows. Old/duplicate or
invalid-time snapshots are rejected; stale/stopped inventory becomes
unavailable, not a false observed Down state. Histories are in memory for the
current session and are not written into machine-specific repository files.

VPN fixtures cover reported backend states, presence types, identity/self dedupe,
zero-peer inventory, profile-address isolation, output limits, deadlines,
in-flight stop and independent staleness. Link/probe tests inject outage and
recovery events. They do not disable host Wi-Fi/Tailscale or require an Internet
reply. Actual inventory/capability handling is exercised separately. Synthetic
screenshots do not establish provider availability or native Ubuntu/GNOME
rendering. See [VALIDATION.md](VALIDATION.md) for recorded platforms and limits.

Provider contracts: [Tailscale CLI](https://tailscale.com/docs/reference/tailscale-cli#status),
[Tailscale status fields](https://github.com/tailscale/tailscale/blob/v1.94.2/ipn/ipnstate/ipnstate.go),
[NetworkManager active connections](https://networkmanager.dev/docs/api/latest/gdbus-org.freedesktop.NetworkManager.Connection.Active.html)
and [IP configuration](https://networkmanager.dev/docs/api/latest/gdbus-org.freedesktop.NetworkManager.IP4Config.html).
