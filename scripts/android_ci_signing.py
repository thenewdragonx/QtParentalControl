#!/usr/bin/env python3
"""Optional persistent CI DEBUG signing key. Never a production key."""
import base64
import binascii
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile

SECRET="QPC_BETA_DEBUG_KEYSTORE_B64"
EXPECTED="QPC_EXPECTED_SIGNER"

def prepare(encoded, directory, keytool="keytool"):
    if not encoded:
        return None
    try:
        # GitHub secrets can contain wrapped Base64; tolerate whitespace only.
        raw=base64.b64decode("".join(encoded.split()),validate=True)
    except (ValueError,binascii.Error):
        raise ValueError("Invalid Base64 for CI debug keystore") from None
    if not raw or len(raw)>48*1024:
        raise ValueError("Invalid CI debug keystore size")
    directory=Path(directory)
    directory.mkdir(mode=0o700,parents=True,exist_ok=True)
    # Validate in a private temporary file before replacing the default debug
    # keystore on the disposable GitHub runner. Never print the bytes.
    fd,tmp=tempfile.mkstemp(prefix=".qpc-debug-",dir=directory)
    try:
        with os.fdopen(fd,"wb") as out:
            out.write(raw)
        clean_env={k:v for k,v in os.environ.items() if k!=SECRET}
        try:
            cert=subprocess.run([keytool,"-exportcert","-alias","androiddebugkey",
                                 "-keystore",tmp,"-storepass","android"],
                                 check=True,capture_output=True,timeout=30,env=clean_env).stdout
        except (OSError,subprocess.SubprocessError):
            raise ValueError("Cannot export the Android debug certificate; check keystore/alias/password") from None
        if not cert or cert[0]!=0x30:
            raise ValueError("Invalid exported debug certificate")
        fingerprint=hashlib.sha256(cert).hexdigest()
        os.replace(tmp,directory/"debug.keystore")
        return fingerprint
    finally:
        Path(tmp).unlink(missing_ok=True)

def main():
    try:
        envfile=os.environ.get("GITHUB_ENV")
        if not envfile:
            raise ValueError("Run signing setup only in GitHub Actions")
        # Modern Android tools use ANDROID_USER_HOME, defaulting to ~/.android.
        location=Path(os.environ.get("ANDROID_USER_HOME") or Path.home()/".android")
        digest=prepare(os.environ.get(SECRET,""),location)
        # Clear any stale expectation for runs without a configured key.
        with open(envfile,"a",encoding="utf-8") as out:
            out.write(f"{EXPECTED}={digest or ''}\n")
        if digest:
            print(f"Configured CI debug certificate SHA-256: {digest}")
        else:
            print("No persistent debug key configured; APK updates across CI runs are not guaranteed.")
        return 0
    except (ValueError,OSError) as exc:
        # Do not expose subprocess stderr, decoded bytes or the environment.
        print("CI debug signing setup failed: "+str(exc),file=sys.stderr)
        return 1

if __name__=="__main__":
    sys.exit(main())
