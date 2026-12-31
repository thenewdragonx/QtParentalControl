#!/usr/bin/env python3
"""Retry only the observed transient Maven Central 429 during Gradle configuration."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import time

RETRY_DELAYS=(60,120)  # at most 3 builds, 180 seconds of backoff
GET_FAILURE=re.compile(r"Could not (?:GET|HEAD) '")
MAVEN_429=re.compile(
    r"Could not (?:GET|HEAD) 'https://repo\.maven\.apache\.org/maven2/[^'\r\n]+'\."
    r" Received status code 429 from server: Too Many Requests\s*$"
)

def retryable(log):
    # Only the observed Gradle classpath-resolution failure. Do not retry
    # compiler, packaging, signing, audit, credential or unrelated HTTP errors.
    if not all(s in log for s in (
            "A problem occurred configuring root project",
            "Could not resolve all artifacts for configuration 'classpath'",
            "BUILD FAILED",
    )):
        return False
    if re.search(r"(?m)(?:^> Task .* FAILED\s*$|Execution failed for task|(?:fatal )?error:)",log):
        return False
    failures=[line for line in log.splitlines() if GET_FAILURE.search(line)]
    return bool(failures) and all(MAVEN_429.search(line) for line in failures)

def run_attempt(command, logfile):
    # Do not invoke a shell or pass secrets. Keep a separate complete log for
    # each attempt while streaming the same diagnostics to the Actions log.
    with logfile.open("w",encoding="utf-8") as out:
        with subprocess.Popen(command,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                              text=True,encoding="utf-8",errors="replace") as process:
            for line in process.stdout:
                out.write(line)
                print(line,end="",flush=True)
            return process.wait()

def build(build_dir,logs,*,runner=run_attempt,sleep=time.sleep):
    logs=Path(logs)
    logs.mkdir(parents=True,exist_ok=True)
    command=["cmake","--build",str(build_dir),"--target","apk","--parallel","2"]
    # Configure once in the workflow; a retry keeps the working C++ objects,
    # Gradle wrapper and the dependency cache in this same runner.
    for i in range(len(RETRY_DELAYS)+1):
        attempt=i+1
        log=logs/f"build-attempt-{attempt}.txt"
        print(f"Android APK build attempt {attempt}/{len(RETRY_DELAYS)+1}",flush=True)
        code=runner(command,log)
        if code==0:
            print(f"Android APK build succeeded on attempt {attempt}",flush=True)
            return 0
        if code<0:
            print("Android APK build terminated by signal; no retry",flush=True)
            return 1
        if not retryable(log.read_text(encoding="utf-8",errors="replace")):
            print("Non-retryable Android APK build failure",flush=True)
            return code
        if i==len(RETRY_DELAYS):
            print("Maven Central HTTP 429 persists: retry limit reached; no APK staging",flush=True)
            return code
        delay=RETRY_DELAYS[i]
        print(f"Maven Central HTTP 429 while resolving Gradle classpath; retry in {delay}s",flush=True)
        sleep(delay)
    raise AssertionError("unreachable")

def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--build-dir",type=Path,default=Path("build-android"))
    p.add_argument("--logs",type=Path,default=Path("logs"))
    args=p.parse_args(argv)
    try:
        return build(args.build_dir,args.logs)
    except OSError as e:
        print(f"Android APK build helper failed: {e}",file=sys.stderr)
        return 1

if __name__=="__main__":
    sys.exit(main())
