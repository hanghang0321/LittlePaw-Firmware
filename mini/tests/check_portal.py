"""Browser check for the self-contained phone page, without a live device."""
from pathlib import Path
from urllib.parse import urlencode, urlsplit
import secrets
from playwright.sync_api import sync_playwright, expect

with sync_playwright() as p:
    browser = p.chromium.launch(channel="chrome", headless=True)
    for endpoint in ("ws://192.0.2.20:18792/voice/ws", "wss://home.example/voice/ws"):
        page = browser.new_page(viewport={"width":375,"height":812},is_mobile=True)
        sent = []
        def handle(route):
            path = urlsplit(route.request.url).path
            if path=="/":
                route.fulfill(path=str(Path(__file__).resolve().parents[1]/"main/index.html"), content_type="text/html")
            elif path=="/api/scan":
                route.fulfill(json={"url":"ws://oldserver:18790/voice/ws","networks":[{"ssid":"DEMO-"+secrets.token_hex(3),"secure":True,"rssi":-45}]})
            elif path=="/api/config":
                sent.append(route.request.post_data_json)
                route.fulfill(json={"ok":True})
            else:
                route.abort()
        page.route("**/*",handle)
        key=secrets.token_hex(24)
        page.goto("http://192.168.4.1/#"+urlencode({"url":endpoint,"token":key}))
        page.locator(".net").click()
        assert key not in page.url
        page.locator("#pass").fill(secrets.token_urlsafe(12))
        page.locator("#go").click()
        expect(page.locator("#token")).to_have_value(key)
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        page.locator("#go").click()
        expect(page.locator("#step")).to_have_text("配网完成")
        assert len(sent)==1 and sent[0]["url"]==endpoint and sent[0]["token"]==key
        page.close()
    browser.close()
    print("PASS: mobile portal and QR pairing for LAN and cloud")
