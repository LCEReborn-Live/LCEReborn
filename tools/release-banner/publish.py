"""Attach a rendered banner to one existing GitHub Release."""

import argparse
import hashlib
from html import escape
from io import BytesIO
import json
import os
import re
from urllib.error import HTTPError, URLError
from urllib.parse import quote, unquote, urlencode, urlsplit
from urllib.request import Request, urlopen

from banner import TEMPLATE_PATH, display_version, render_banner


START = "<!-- release-banner:start -->"
END = "<!-- release-banner:end -->"
ASSET_LABEL = "LCEReborn Live generated release banner"
ASSET_NAME = re.compile(r"release-banner-[0-9a-f]{24}\.png")


class GitHub:
    def __init__(self, repository, token):
        if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repository):
            raise ValueError("Expected a GitHub repository in owner/name form.")
        self.repository = repository
        self.token = token

    def request(self, path, *, method="GET", body=None, raw=False, upload=False):
        host = "uploads.github.com" if upload else "api.github.com"
        headers = {
            "Accept": "application/vnd.github.raw+json" if raw else "application/vnd.github+json",
            "Authorization": f"Bearer {self.token}",
            "User-Agent": "LCEReborn-Release-Banner",
            "X-GitHub-Api-Version": "2022-11-28",
        }
        if upload:
            headers["Content-Type"] = "image/png"
        elif body is not None:
            headers["Content-Type"] = "application/json"
            body = json.dumps(body).encode("utf-8")
        request = Request(f"https://{host}/repos/{self.repository}{path}", data=body,
                          headers=headers, method=method)
        try:
            with urlopen(request, timeout=30) as response:
                data = response.read()
        except HTTPError as error:
            raise RuntimeError(f"GitHub {method} {path} returned HTTP {error.code}: {error.reason}") from None
        except URLError as error:
            raise RuntimeError(f"GitHub {method} {path} failed: {error.reason}") from None
        return data if raw else json.loads(data) if data else None


def without_banner(body):
    if START not in body and END not in body:
        return body
    if body.count(START) != 1 or body.count(END) != 1 or body.index(END) < body.index(START):
        raise ValueError("The release contains malformed or duplicate banner markers.")
    before, _, rest = body.partition(START)
    _, _, after = rest.partition(END)
    for separator in ("\r\n\r\n", "\n\n"):
        if after.startswith(separator):
            after = after[len(separator):]
            break
    return before + after


def with_banner(body, url, tag):
    return (
        f"{START}\n"
        "<p align=\"center\">\n"
        f'  <img src="{escape(url)}" width="800" alt="LCEReborn Live — {escape(display_version(tag))}">\n'
        "</p>\n"
        f"{END}\n\n"
        + without_banner(body)
    )


def template_at_tag(api, tag):
    ref = api.request("/git/ref/tags/" + quote(tag, safe="/"))
    if ref["ref"] != f"refs/tags/{tag}":
        raise ValueError("GitHub returned a different tag reference.")
    target = ref["object"]
    seen = set()
    while target["type"] == "tag" and target["sha"] not in seen:
        seen.add(target["sha"])
        target = api.request("/git/tags/" + target["sha"])["object"]
    if target["type"] != "commit":
        raise ValueError("The release tag does not point to a commit.")
    return api.request(f"/contents/{TEMPLATE_PATH}?{urlencode({'ref': target['sha']})}", raw=True)


def release_assets(api, release_path):
    page = 1
    while True:
        assets = api.request(f"{release_path}/assets?per_page=100&page={page}")
        yield from assets
        if len(assets) < 100:
            return
        page += 1


def is_managed(asset):
    return asset.get("label") == ASSET_LABEL and ASSET_NAME.fullmatch(asset["name"]) is not None


def publish(api, tag, release_id=None):
    display_version(tag)
    if release_id is None:
        release_id = api.request("/releases/tags/" + quote(tag, safe=""))["id"]
    release_path = f"/releases/{release_id}"

    def get_release():
        release = api.request(release_path)
        if release["id"] != release_id or release["tag_name"] != tag or release["draft"]:
            raise ValueError("The supplied release ID and tag must identify the same published release.")
        return release

    release = get_release()
    without_banner(release.get("body") or "")
    template = template_at_tag(api, tag)
    png = BytesIO()
    render_banner(BytesIO(template), tag).save(png, format="PNG")
    data = png.getvalue()
    digest = hashlib.sha256(data).hexdigest()
    name = f"release-banner-{digest[:24]}.png"
    assets = list(release_assets(api, release_path))
    asset = next((entry for entry in assets if entry["name"] == name), None)
    if asset is not None and not is_managed(asset):
        raise ValueError(f"The release already has an unrelated asset named {name}.")
    if release.get("immutable") and (asset is None or asset.get("state") != "uploaded"):
        raise ValueError("GitHub has locked the assets of this published release.")

    if asset is not None and asset.get("state") == "starter":
        api.request(f"/releases/assets/{asset['id']}", method="DELETE")
        assets.remove(asset)
        asset = None
    if asset is None:
        query = urlencode({"name": name, "label": ASSET_LABEL})
        asset = api.request(f"{release_path}/assets?{query}", method="POST", body=data, upload=True)

    if (asset["name"] != name or asset.get("state") != "uploaded" or asset["size"] != len(data)
            or asset.get("digest") not in (None, f"sha256:{digest}")):
        raise ValueError("GitHub did not confirm the expected banner upload.")
    url = asset["browser_download_url"]
    parsed = urlsplit(url)
    expected_path = f"/{api.repository}/releases/download/{tag}/{name}"
    if parsed.scheme != "https" or parsed.netloc != "github.com" or unquote(parsed.path) != expected_path:
        raise ValueError("GitHub returned a banner URL for a different release.")

    # Read the current description after upload, including edits made while it was in progress.
    release = get_release()
    body = release.get("body") or ""
    updated = with_banner(body, url, tag)
    if updated != body:
        result = api.request(release_path, method="PATCH", body={"body": updated})
        if result["id"] != release_id or result["tag_name"] != tag or result["body"] != updated:
            raise ValueError("GitHub did not confirm the expected release description.")
    if not release.get("immutable"):
        for old in assets:
            if old["id"] != asset["id"] and is_managed(old):
                api.request(f"/releases/assets/{old['id']}", method="DELETE")
    return url


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--release-id", type=int)
    args = parser.parse_args()
    token = os.environ.get("GH_TOKEN")
    if not token:
        parser.error("GH_TOKEN is required for release publication.")
    try:
        url = publish(GitHub(args.repo, token), args.tag, args.release_id)
    except (OSError, RuntimeError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Release {args.tag}: {url}")


if __name__ == "__main__":
    main()
