"""Offline regression tests; no real test or production key is generated."""
import base64
import contextlib
import hashlib
import io
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import android_ci_signing as signing

class SigningTests(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root=Path(tmp.name)
        self.android=self.root/"android home"
        self.key=self.android/"debug.keystore"
        self.envfile=self.root/"envfile"
        self.encoded=base64.b64encode(b"dummy fixture (not a keystore)").decode()
        self.der=b"\x30\x03xyz"

    def test_no_secret_no_key_written(self):
        with patch.object(signing.subprocess,"run") as run:
            self.assertIsNone(signing.prepare("",self.android))
            self.assertFalse(self.android.exists())
            run.assert_not_called()

    def test_valid_export_and_private_mode(self):
        with patch.object(signing.subprocess,"run",return_value=subprocess.CompletedProcess([],0,self.der)) as run, \
             patch.dict(os.environ,{signing.SECRET:self.encoded}):
            self.assertEqual(signing.prepare(self.encoded,self.android),hashlib.sha256(self.der).hexdigest())
            self.assertEqual(self.key.read_bytes(),base64.b64decode(self.encoded))
            self.assertEqual(stat.S_IMODE(self.key.stat().st_mode),0o600)
            self.assertNotIn(signing.SECRET,run.call_args.kwargs["env"])
            self.assertIn("androiddebugkey",run.call_args.args[0])
            self.assertEqual(list(self.android.iterdir()),[self.key])

    def test_invalid_base64_or_size(self):
        for bad in ("not-base64!", "  ", base64.b64encode(b"x"*(48*1024+1)).decode()):
            with self.assertRaises(ValueError):signing.prepare(bad,self.android)
        self.assertFalse(self.android.exists())

    def test_wrong_password_preserves_existing_key(self):
        self.android.mkdir()
        self.key.write_bytes(b"existing")
        with patch.object(signing.subprocess,"run",side_effect=subprocess.CalledProcessError(1,["keytool"])), \
             self.assertRaises(ValueError):signing.prepare(self.encoded,self.android)
        self.assertEqual(self.key.read_bytes(),b"existing")
        self.assertEqual(list(self.android.iterdir()),[self.key])

    def test_export_not_certificate_rejected(self):
        with patch.object(signing.subprocess,"run",return_value=subprocess.CompletedProcess([],0,b"not DER")), \
             self.assertRaises(ValueError):signing.prepare(self.encoded,self.android)
        self.assertEqual(list(self.android.iterdir()),[])

    def test_main_exports_fingerprint_only(self):
        env={"GITHUB_ENV":str(self.envfile),"ANDROID_USER_HOME":str(self.android),signing.SECRET:self.encoded}
        with patch.dict(os.environ,env),patch.object(signing.subprocess,"run",return_value=subprocess.CompletedProcess([],0,self.der)), \
             contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(signing.main(),0)
        digest=hashlib.sha256(self.der).hexdigest()
        self.assertEqual(self.envfile.read_text(),f"{signing.EXPECTED}={digest}\n")
        self.assertNotIn(self.encoded,out.getvalue())
        self.assertIn(digest,out.getvalue())

    def test_main_missing_or_invalid_secret(self):
        env={"GITHUB_ENV":str(self.envfile),"ANDROID_USER_HOME":str(self.android),signing.SECRET:"invalid!"}
        with patch.dict(os.environ,env),contextlib.redirect_stderr(io.StringIO()),contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(signing.main(),1)
            self.assertFalse(self.envfile.exists())
            os.environ[signing.SECRET]=""
            self.assertEqual(signing.main(),0)
            self.assertEqual(self.envfile.read_text(),f"{signing.EXPECTED}=\n")
        self.assertFalse(self.android.exists())

if __name__=="__main__":unittest.main()
