# SPDX-License-Identifier: GPL-3.0-or-later
"""Downloads: HTTPS only (plain http just for loopback, so a local test server works), strict size limits,
no certificate-check switch, redirects may not downgrade to http."""

from __future__ import annotations

import ipaddress
import os
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

from . import __version__


class FetchError(Exception):
    pass


def _loopback(host: str | None) -> bool:
    if not host:
        return False
    if host == "localhost":
        return True
    try:
        return ipaddress.ip_address(host).is_loopback
    except ValueError:
        return False


def check_url(url: str) -> urllib.parse.ParseResult:
    u = urllib.parse.urlparse(url)
    if u.scheme == "https" and u.hostname:
        return u
    if u.scheme == "http" and _loopback(u.hostname):
        return u
    raise FetchError(f"refusing {url!r}: only https:// URLs are accepted")


class _Redirects(urllib.request.HTTPRedirectHandler):
    max_redirections = 4

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        check_url(newurl)
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def fetch(url: str, max_bytes: int, timeout: float = 20.0, allow_local: bool = False) -> bytes:
    """Returns the body, or raises FetchError. With allow_local, `file://` URLs and plain paths are read from disk
    (for catalogues kept in a folder)."""
    if allow_local:
        path = None
        if url.startswith("file://"):
            path = urllib.parse.unquote(urllib.parse.urlparse(url).path)
        elif "://" not in url:
            path = url
        if path is not None:
            p = Path(path)
            if not p.is_file():
                raise FetchError(f"no such file: {path}")
            if p.stat().st_size > max_bytes:
                raise FetchError(f"{path} is larger than {max_bytes} bytes")
            return p.read_bytes()
    check_url(url)
    opener = urllib.request.build_opener(_Redirects())
    req = urllib.request.Request(url, headers={"User-Agent": f"pulsar-widget/{__version__}", "Accept": "*/*"})
    try:
        with opener.open(req, timeout=timeout) as resp:
            length = resp.headers.get("Content-Length")
            if length and length.isdigit() and int(length) > max_bytes:
                raise FetchError(f"{url} is larger than {max_bytes} bytes")
            data = resp.read(max_bytes + 1)
    except FetchError:
        raise
    except urllib.error.HTTPError as e:
        raise FetchError(f"{url}: HTTP {e.code}") from e
    except (urllib.error.URLError, OSError, ValueError) as e:
        raise FetchError(f"{url}: {getattr(e, 'reason', e)}") from e
    if len(data) > max_bytes:
        raise FetchError(f"{url} is larger than {max_bytes} bytes")
    return data


def join(base: str, ref: str) -> str:
    """Resolves a URL from an index against the index's own location (URL or file path)."""
    if "://" in ref:
        return ref
    if "://" in base:
        return urllib.parse.urljoin(base, ref)
    return str(Path(base).resolve().parent / ref)
