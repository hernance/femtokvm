# Network Recovery — Ubuntu

Via serial console. Tested on Ubuntu 20.04, 22.04, 24.04.

## Check interface state

```bash
ip link show
ip addr show
```

## Bring interface up

```bash
ip link set enp3s0 up
dhclient enp3s0
```

## Restart NetworkManager

```bash
systemctl restart NetworkManager
```

## Netplan (Ubuntu Server 18.04+)

```bash
cat /etc/netplan/*.yaml
netplan apply
```

## Confirm recovery

```bash
ip addr show
ping -c 3 8.8.8.8
```

## Notes

Interface names vary by hardware (eth0, enp3s0, eno1). Use `ip link show` first.
On older Ubuntu, edit `/etc/network/interfaces` and run `ifup eth0`.
