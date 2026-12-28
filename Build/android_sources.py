"""Download pinned Android build inputs into a reusable local cache."""
import hashlib
from http.client import IncompleteRead
from pathlib import Path
from tempfile import NamedTemporaryFile
import time
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen


def download(entry, destination: Path, *, limit=None):
    size = entry.get('size')
    if limit is None:
        limit = size
    if not limit or (size is not None and not 0 < size <= limit):
        raise ValueError('Unexpected Android dependency size.')
    expected = entry['sha256']
    if destination.is_file():
        length = destination.stat().st_size
        if length <= limit and (size is None or length == size):
            with destination.open('rb') as current:
                if hashlib.file_digest(current, 'sha256').hexdigest() == expected:
                    return

    destination.parent.mkdir(parents=True, exist_ok=True)
    request = Request(entry['url'], headers={'User-Agent': 'Dungeon-Runners-Launcher-Build'})
    for attempt in range(3):
        temporary = None
        delay = 1 << attempt
        try:
            digest = hashlib.sha256()
            length = 0
            with urlopen(request, timeout=90) as response:
                with NamedTemporaryFile(dir=destination.parent, suffix='.pending', delete=False) as out:
                    temporary = Path(out.name)
                    while block := response.read(1024 * 1024):
                        length += len(block)
                        if length > limit or (size is not None and length > size):
                            raise ValueError('Android dependency exceeds its size limit.')
                        digest.update(block)
                        out.write(block)
            if (size is not None and length != size) or digest.hexdigest() != expected:
                raise ValueError('Android dependency checksum differs for ' + destination.name)
            temporary.replace(destination)
            return
        except HTTPError as error:
            error.close()
            if attempt == 2 or error.code not in (408, 429, 500, 502, 503, 504):
                raise
            retry = (error.headers or {}).get('Retry-After')
            if retry:
                if not retry.isdecimal() or int(retry) > 45:
                    raise
                delay = max(delay, int(retry))
        except (URLError, TimeoutError, ConnectionError, IncompleteRead):
            if attempt == 2:
                raise
        finally:
            if temporary is not None:
                temporary.unlink(missing_ok=True)
        time.sleep(delay)
