"""Serves a published page, opens it in Chrome with a profile of its own and prints what the page logged.
Usage: python run_page.py <folder> <port> <seconds> [--page shaders.html] [--window] [--keep-open] [chrome flags]
Ends when the page logs PAGE DONE, or after the seconds; --keep-open: a window, until it is closed."""
import os
import subprocess
import sys
import tempfile
import time

CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
args = sys.argv[1:]
folder, port, seconds = args[0], args[1], float(args[2])
rest = args[3:]
keep_open = "--keep-open" in rest
window = keep_open or "--window" in rest
rest = [option for option in rest if option not in ("--window", "--keep-open")]
page = rest.pop(rest.index("--page") + 1) if "--page" in rest else "index.html"
if "--page" in rest:
    rest.remove("--page")
end = "PAGE DONE"
here = os.path.dirname(os.path.abspath(__file__))
sys.stdout.reconfigure(encoding="utf-8")
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temp:
    log = os.path.join(temp, "page.log")
    server = subprocess.Popen([sys.executable, os.path.join(here, "serve.py"), folder, port, log])
    time.sleep(0.7)
    flags = [] if window else ["--headless=new"]
    chrome = subprocess.Popen([CHROME, *flags, f"--user-data-dir={temp}\\profile", "--no-first-run", "--no-default-browser-check",
                               "--autoplay-policy=no-user-gesture-required", "--window-size=1000,900", *rest,
                               f"http://localhost:{port}/{page}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    deadline = time.time() + seconds
    text = ""
    while time.time() < deadline and end not in text:
        time.sleep(0.3)
        text = open(log, encoding="utf-8").read() if os.path.exists(log) else ""
    if keep_open:
        print("Close the window to end", flush=True)
    else:
        chrome.terminate()
    chrome.wait()
    server.terminate()
    server.wait()
    print(text if end in text else text + "TIMEOUT: the page didn't finish")
sys.exit(0 if end in text and "FAIL" not in text and "ERROR" not in text else 1)
