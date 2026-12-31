#!/usr/bin/env python3
"""
Tailscale Manager for Pulsar VPN
Provides safe queries and controls for Tailscale daemon and status without exposing to public internet.
"""

import json
import logging
import os
import shutil
import subprocess
from typing import Dict, Any, Optional, List

logger = logging.getLogger("PulsarVPN.Tailscale")


class TailscaleManager:
    def __init__(self):
        self.tailscale_bin = shutil.which("tailscale")

    def is_installed(self) -> bool:
        return self.tailscale_bin is not None

    def get_status(self) -> Dict[str, Any]:
        """
        Returns a structured dictionary with Tailscale connection status.
        """
        if not self.is_installed():
            return {
                "installed": False,
                "running": False,
                "backend_state": "NotInstalled",
                "ip": None,
                "hostname": None,
                "magic_dns": None,
                "peers": []
            }

        try:
            res = subprocess.run(
                [self.tailscale_bin, "status", "--json"],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                timeout=5
            )
            if res.returncode != 0:
                return {
                    "installed": True,
                    "running": False,
                    "backend_state": "Stopped",
                    "error": res.stderr.strip(),
                    "ip": None,
                    "hostname": None,
                    "magic_dns": None,
                    "peers": []
                }

            data = json.loads(res.stdout)
            backend_state = data.get("BackendState", "Unknown")
            self_node = data.get("Self") or {}
            tailscale_ips = self_node.get("TailscaleIPs", [])
            primary_ip = tailscale_ips[0] if tailscale_ips else None

            peers = []
            peers_dict = data.get("Peer") or {}
            for peer_key, peer_data in peers_dict.items():
                p_ips = peer_data.get("TailscaleIPs", [])
                peers.append({
                    "id": peer_key,
                    "hostname": peer_data.get("HostName", "Unknown"),
                    "os": peer_data.get("OS", "unknown"),
                    "ip": p_ips[0] if p_ips else None,
                    "online": peer_data.get("Online", False),
                    "last_seen": peer_data.get("LastSeen", "")
                })

            return {
                "installed": True,
                "running": backend_state == "Running",
                "backend_state": backend_state,
                "ip": primary_ip,
                "all_ips": tailscale_ips,
                "hostname": self_node.get("HostName"),
                "magic_dns": self_node.get("DNSName", "").rstrip("."),
                "auth_url": data.get("AuthURL"),
                "peers": peers
            }
        except Exception as e:
            logger.error(f"Error querying tailscale status: {e}")
            return {
                "installed": True,
                "running": False,
                "backend_state": "Error",
                "error": str(e),
                "ip": None,
                "hostname": None,
                "magic_dns": None,
                "peers": []
            }

    last_error = ""

    def _daemon_up(self) -> bool:
        """tailscaled answers? (`tailscale status` exits 0 or reports a login state, not 'failed to connect')"""
        try:
            r = subprocess.run([self.tailscale_bin, "status", "--json"], capture_output=True, text=True, timeout=5)
            return bool(r.stdout.strip().startswith("{"))
        except Exception:
            return False

    def _ensure_daemon(self) -> bool:
        """Start tailscaled when it is not running (needs one polkit prompt) and let this user control it."""
        import getpass
        import time
        if self._daemon_up():
            return True
        user = getpass.getuser()
        try:
            subprocess.run(
                ["pkexec", "sh", "-c",
                 'systemctl enable --now tailscaled && for i in 1 2 3 4 5 6 7 8 9 10; do '
                 '[ -S /var/run/tailscale/tailscaled.sock ] && break; sleep 1; done; '
                 '"$1" set --operator="$2"', "sh", self.tailscale_bin, user],
                capture_output=True, text=True, timeout=60)
        except Exception as e:
            logger.error(f"Failed to start tailscaled: {e}")
        for _ in range(10):
            if self._daemon_up():
                return True
            time.sleep(0.5)
        return False

    def start_connection(self) -> Optional[str]:
        """
        Starts tailscaled if needed, then `tailscale up`. Returns the login URL when the user has to
        sign in. On failure returns None and sets self.last_error ("not_installed", "daemon_failed",
        "up_failed"); on success last_error is "".
        """
        import re
        import threading
        import time
        self.last_error = ""
        if not self.is_installed():
            self.last_error = "not_installed"
            return None
        if not self._ensure_daemon():
            self.last_error = "daemon_failed"
            return None
        try:
            proc = subprocess.Popen([self.tailscale_bin, "up", "--accept-routes=false"],
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            lines: List[str] = []
            threading.Thread(target=lambda: [lines.append(l) for l in proc.stdout], daemon=True).start()
            deadline = time.time() + 25
            while time.time() < deadline:
                m = re.search(r"https://\S+", "".join(lines))
                if m:
                    return m.group(0)
                if proc.poll() is not None:
                    break
                if self.get_status().get("backend_state") == "Running":
                    return None
                time.sleep(0.5)
            if proc.poll() is None:
                return None  # still waiting (e.g. slow network); the UI refreshes the state
            if proc.returncode != 0:
                self.last_error = "up_failed"
                self.last_detail = "".join(lines).strip()[-400:]
            return None
        except Exception as e:
            logger.error(f"Failed to start tailscale: {e}")
            self.last_error = "up_failed"
            self.last_detail = str(e)
            return None

    def stop_connection(self) -> bool:
        """
        Disconnects tailscale.
        """
        if not self.is_installed():
            return False
        try:
            res = subprocess.run(
                ["pkexec", self.tailscale_bin, "down"],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                timeout=10
            )
            return res.returncode == 0
        except Exception as e:
            logger.error(f"Failed to stop tailscale: {e}")
            return False
