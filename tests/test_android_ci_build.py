"""Offline regression tests for bounded Gradle classpath 429 retries."""
import contextlib
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import android_ci_build as m

RATE="""FAILURE: Build failed with an exception.
A problem occurred configuring root project 'android-build'.
> Could not resolve all artifacts for configuration 'classpath'.
    > Could not GET 'https://repo.maven.apache.org/maven2/org/ow2/asm/asm/9.8/asm-9.8.pom'. Received status code 429 from server: Too Many Requests
BUILD FAILED in 10s
ninja: build stopped: subcommand failed.
"""
COMPILE="FAILED: CMakeFiles/parent_client.dir/client.cpp.o\nclient.cpp:5:3: error: invalid type\n"

class RetryTests(unittest.TestCase):
    def setUp(self):
        d=tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.root=Path(d.name)
        self.logs=self.root/"logs"
        self.builddir=self.root/"build with spaces"
        self.sleep=Mock()

    def run_results(self,results):
        values=iter(results)
        def runner(cmd,path):
            status,log=next(values)
            path.write_text(log,encoding="utf-8")
            return status
        mock=Mock(side_effect=runner)
        with contextlib.redirect_stdout(io.StringIO()) as out:
            code=m.build(self.builddir,self.logs,runner=mock,sleep=self.sleep)
        return code,mock,out.getvalue()

    def test_observed_429(self):
        self.assertTrue(m.retryable(RATE))
    def test_multiple_maven_429(self):
        self.assertTrue(m.retryable(RATE+RATE))
    def test_permanent_or_unrelated_failures(self):
        for log in (COMPILE, "BUILD FAILED", RATE.replace("429","404"),
                    RATE.replace("429","401"),RATE.replace("429","503"),
                    RATE.replace("repo.maven.apache.org","other.invalid"),
                    RATE.replace("'classpath'","'runtimeClasspath'"),
                    RATE.replace("Received status code 429","connection timed out"),
                    RATE+COMPILE,RATE+"> Task :compileDebugJavaWithJavac FAILED\n",
                    RATE+"Could not GET 'https://other.invalid/a'. Received status code 403 from server: Forbidden\n"):
            with self.subTest(log=log):
                self.assertFalse(m.retryable(log))
    def test_success_without_retry(self):
        code,run,output=self.run_results([(0,"BUILD SUCCESSFUL")])
        self.assertEqual(code,0)
        run.assert_called_once()
        self.sleep.assert_not_called()
    def test_recover_after_first_failure(self):
        code,run,output=self.run_results([(1,RATE),(0,"BUILD SUCCESSFUL")])
        self.assertEqual(code,0)
        self.assertEqual(run.call_count,2)
        self.sleep.assert_called_once_with(60)
        self.assertIn("succeeded on attempt 2",output)
        self.assertIn(RATE,(self.logs/"build-attempt-1.txt").read_text())
        self.assertEqual((self.logs/"build-attempt-2.txt").read_text(),"BUILD SUCCESSFUL")
        expected=["cmake","--build",str(self.builddir),"--target","apk","--parallel","2"]
        self.assertEqual([a.args[0] for a in run.call_args_list],[expected,expected])
    def test_bounded_exhaustion(self):
        code,run,out=self.run_results([(1,RATE)]*3)
        self.assertEqual(code,1)
        self.assertEqual(run.call_count,3)
        self.assertEqual([x.args[0] for x in self.sleep.call_args_list],[60,120])
        self.assertIn("retry limit reached",out)
    def test_real_error_after_transient(self):
        code,run,out=self.run_results([(1,RATE),(7,COMPILE)])
        self.assertEqual(code,7)
        self.assertEqual(run.call_count,2)
        self.sleep.assert_called_once_with(60)
    def test_no_retry_compiler_error(self):
        code,run,out=self.run_results([(9,COMPILE)])
        self.assertEqual(code,9)
        run.assert_called_once()
        self.sleep.assert_not_called()
    def test_no_retry_signal(self):
        code,run,out=self.run_results([(-15,RATE)])
        self.assertEqual(code,1)
        run.assert_called_once()
        self.sleep.assert_not_called()
    def test_real_subprocess_log_and_exit(self):
        self.logs.mkdir()
        log=self.logs/"test.txt"
        with contextlib.redirect_stdout(io.StringIO()) as out:
            code=m.run_attempt([sys.executable,"-c","import sys; print('fixture'); sys.exit(7)"],log)
        self.assertEqual(code,7)
        self.assertEqual(log.read_text(),"fixture\n")
        self.assertEqual(out.getvalue(),"fixture\n")
    def test_spawn_failure_nonzero(self):
        with patch.object(m,"build",side_effect=OSError("not found")),contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(m.main(["--logs",str(self.logs)]),1)

if __name__=="__main__":unittest.main()
