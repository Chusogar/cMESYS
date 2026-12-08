#!/usr/bin/env python3
"""play_upload.py - uploads cMESYS's Android App Bundles (dist/play/*.aab,
built with PLAY=1 build_apk.sh / build_arcade.sh) to Google Play with the
Google Play Developer API, each one to a track of its app.

    pip install google-api-python-client google-auth
    python3 play_upload.py --key service-account.json [--track internal]
                           [--status draft|completed] [aab ...]

The service account (Google Cloud), with the Play Console's permission to
release apps ("Users and permissions": invite its e-mail, "Release apps to
testing tracks" / "Release to production"). Each app must exist in the Play
Console first (created by hand, with its package name: com.chusogar.cmesys.
<machine>, com.chusogar.cmesys.arcade); Play takes its first bundle's key as
the upload key (the app signing key is Play's: "Play App Signing").

--status draft (the default) leaves each release as a draft of the track, to
finish in the Console (its notes, its countries); completed rolls it out.
"""
import argparse
import glob
import os
import sys
import zipfile


def package_of(aab):
    """The package name in the bundle's protobuf manifest (the string after
    the 'package' attribute, without a protobuf parser)."""
    with zipfile.ZipFile(aab) as z:
        data = z.read("base/manifest/AndroidManifest.xml")
    i = data.find(b"com.chusogar.cmesys.")
    if i < 0:
        sys.exit(f"{aab}: no com.chusogar.cmesys package in its manifest")
    j = i
    while j < len(data) and (chr(data[j]).isalnum() or data[j] in b"._"):
        j += 1
    return data[i:j].decode()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--key", required=True, help="the service account's JSON key")
    ap.add_argument("--track", default="internal", help="internal, alpha, beta or production")
    ap.add_argument("--status", default="draft", choices=["draft", "completed"])
    ap.add_argument("aab", nargs="*")
    a = ap.parse_args()
    from google.oauth2 import service_account
    from googleapiclient.discovery import build
    from googleapiclient.http import MediaFileUpload

    here = os.path.dirname(os.path.abspath(__file__))
    aabs = a.aab or sorted(glob.glob(os.path.join(here, "..", "..", "..", "..", "dist", "play", "*.aab")))
    if not aabs:
        sys.exit("no .aab (PLAY=1 main/ports/android/build_apk.sh / build_arcade.sh)")
    creds = service_account.Credentials.from_service_account_file(
        a.key, scopes=["https://www.googleapis.com/auth/androidpublisher"])
    api = build("androidpublisher", "v3", credentials=creds, cache_discovery=False)
    failed = []
    for aab in aabs:
        pkg = package_of(aab)
        try:
            edit = api.edits().insert(packageName=pkg, body={}).execute()["id"]
            media = MediaFileUpload(aab, mimetype="application/octet-stream", resumable=True)
            vc = api.edits().bundles().upload(packageName=pkg, editId=edit, media_body=media).execute()["versionCode"]
            api.edits().tracks().update(packageName=pkg, editId=edit, track=a.track, body={
                "track": a.track,
                "releases": [{"versionCodes": [str(vc)], "status": a.status}],
            }).execute()
            api.edits().commit(packageName=pkg, editId=edit).execute()
            print(f"{pkg}: version {vc} -> {a.track} ({a.status})")
        except Exception as e:      # (the others go on)
            print(f"{pkg}: {e}", file=sys.stderr)
            failed.append(pkg)
    if failed:
        sys.exit("failed: " + " ".join(failed))


if __name__ == "__main__":
    main()
