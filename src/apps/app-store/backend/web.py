"""Fetching from the web for the App Store, with nothing but Python's urllib.

GitHub's API answers a computer that hasn't signed in 60 times an hour. So
every answer is kept in the cache with its ETag, and asked for again with that
tag: when nothing changed, GitHub answers "304 Not Modified", which doesn't
count against the limit, and the kept answer is used.
"""

import hashlib
import http.client
import json
import os
import re
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

USER_AGENT = "Mavernix-App-Store"
TIMEOUT_SECONDS = 30
CHUNK_BYTES = 64 * 1024
MAX_DOWNLOAD_BYTES = 512 * 1024 * 1024
ALLOWED_GITHUB_HOSTS = {
    "api.github.com",
    "github.com",
    "objects.githubusercontent.com",
    "release-assets.githubusercontent.com",
    "raw.githubusercontent.com",
}


class StoreProblem(Exception):
    """Something went wrong that the user should read about, in words they understand.
    `status` is the HTTP status when the web answered with one, else None."""

    def __init__(self, message, status=None):
        super().__init__(message)
        self.status = status


def api_base():
    # MAVERNIX_APP_STORE_API points the store at another copy of GitHub's API,
    # such as the tests' local server.
    return os.environ.get("MAVERNIX_APP_STORE_API", "https://api.github.com").rstrip("/")


def _validate_url(url):
    parsed = urllib.parse.urlsplit(url)
    scheme = parsed.scheme.lower()
    host = (parsed.hostname or "").lower()
    if not host:
        raise StoreProblem(f"Refusing invalid URL: {url}")

    override = os.environ.get("MAVERNIX_APP_STORE_API", "").strip()
    if override:
        ov = urllib.parse.urlsplit(override)
        ov_host = (ov.hostname or "").lower()
        if scheme == "http" and host in ("127.0.0.1", "localhost", ov_host) and host == ov_host:
            return
        if scheme == "https" and (host in ALLOWED_GITHUB_HOSTS or host == ov_host):
            return
        raise StoreProblem(f"Refusing disallowed URL scheme or host: {url}")

    if scheme != "https" or host not in ALLOWED_GITHUB_HOSTS:
        raise StoreProblem(f"Refusing disallowed URL scheme or host: {url}")


class _SafeRedirectHandler(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        _validate_url(newurl)
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def safe_file_name(text):
    """`text` (a release's tag, say) as one file name: nothing but letters,
    digits, . - and _, and no dot first."""
    return re.sub(r"[^A-Za-z0-9_.-]|^\.", "_", text)


def cache_folder():
    cache = os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache"
    return Path(cache) / "mavernix" / "app-store"


def _request(url, headers=None):
    _validate_url(url)
    return urllib.request.Request(url, headers={"User-Agent": USER_AGENT, **(headers or {})})


def _open(request):
    """Opens `request`, turning the ways it can fail into a StoreProblem."""
    _validate_url(request.full_url)
    opener = urllib.request.build_opener(_SafeRedirectHandler())
    try:
        return opener.open(request, timeout=TIMEOUT_SECONDS)
    except urllib.error.HTTPError as error:
        if error.code == 304:
            raise
        if error.code in (403, 429) and error.headers.get("X-RateLimit-Remaining") == "0":
            reset = int(error.headers.get("X-RateLimit-Reset", "0"))
            raise StoreProblem(
                "GitHub has answered as many questions from this computer as it allows for now. "
                f"Try again after {time.strftime('%H:%M', time.localtime(reset))}."
            ) from error
        raise StoreProblem(f"GitHub answered {request.full_url} with {error.code} {error.reason}.", error.code) from error
    except (urllib.error.URLError, TimeoutError, OSError) as error:
        reason = getattr(error, "reason", error)
        raise StoreProblem(f"Couldn't reach {urllib.parse.urlsplit(request.full_url).netloc}: {reason}.") from error


def get_json(path):
    """The API's answer for `path` (such as "orgs/Mavernix/repos"), from the cache if it hasn't changed."""
    url = f"{api_base()}/{path}"
    kept_file = cache_folder() / "answers" / (hashlib.sha256(url.encode()).hexdigest() + ".json")
    kept = None
    if kept_file.is_file():
        kept = json.loads(kept_file.read_text())

    headers = {"Accept": "application/vnd.github+json"}
    if kept is not None and kept.get("etag"):
        headers["If-None-Match"] = kept["etag"]
    try:
        with _open(_request(url, headers)) as response:
            answer = json.load(response)
            etag = response.headers.get("ETag")
    except urllib.error.HTTPError as error:
        # Only a 304 gets here: nothing changed since the kept answer.
        if error.code == 304 and kept is not None:
            return kept["answer"]
        raise StoreProblem(f"GitHub answered {url} with {error.code} {error.reason}.") from error

    kept_file.parent.mkdir(parents=True, exist_ok=True)
    kept_file.write_text(json.dumps({"etag": etag, "answer": answer}))
    return answer


def download(url, destination, sha256=None, on_progress=None):
    """Downloads `url` to the file `destination`.

    With `sha256`, the file must have that checksum, or it isn't kept.
    `on_progress(done_bytes, total_bytes)` is called as it arrives; total_bytes
    is 0 when the server doesn't say.
    """
    _validate_url(url)
    destination = Path(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{destination.name}.", suffix=".part", dir=str(destination.parent))
    partial = Path(tmp_name)
    checksum = hashlib.sha256()

    try:
        with _open(_request(url)) as response, os.fdopen(fd, "wb") as file:
            fd = -1
            total = int(response.headers.get("Content-Length") or 0)
            if total > MAX_DOWNLOAD_BYTES:
                raise StoreProblem(f"{destination.name} is too large to download ({total} bytes).")
            done = 0
            while chunk := response.read(CHUNK_BYTES):
                done += len(chunk)
                if done > MAX_DOWNLOAD_BYTES:
                    raise StoreProblem(f"{destination.name} exceeded the maximum download size.")
                file.write(chunk)
                checksum.update(chunk)
                if on_progress is not None:
                    on_progress(done, total)
        if sha256 is not None and checksum.hexdigest() != sha256:
            raise StoreProblem(f"{destination.name} didn't arrive intact (its checksum is wrong). Try again.")
        partial.replace(destination)
        return destination
    except (http.client.HTTPException, ConnectionError, TimeoutError) as error:
        partial.unlink(missing_ok=True)
        raise StoreProblem(f"{destination.name} stopped arriving partway ({error}). Try again.") from error
    except Exception:
        if fd >= 0:
            os.close(fd)
        partial.unlink(missing_ok=True)
        raise
