"""
AWS Lambda webhook receiver -> Discord notification.

Accepts a request (any HTTP method), validates the `x-api-key` header, and forwards the JSON
body to a Discord channel via a Discord webhook.

Works behind API Gateway (REST or HTTP API) or a Lambda Function URL.

Environment variables:
    API_KEY             - the secret key clients must send in the `x-api-key` header
    DISCORD_WEBHOOK_URL - e.g. https://discord.com/api/webhooks/<id>/<token>

Dependencies:
    None (uses only the Python standard library).
"""

import base64
import hmac
import json
import os
import urllib.error
import urllib.request
from datetime import datetime, timezone

# ---------------------------------------------------------------------------
# Configuration (placeholders until real values are provided)
# ---------------------------------------------------------------------------
API_KEY = os.environ.get("API_KEY", "65abbce2-c466-4c60-9e05-b28bf9d9ec9b")
DISCORD_WEBHOOK_URL = os.environ.get(
    "DISCORD_WEBHOOK_URL",
    "https://discord.com/api/webhooks/<webhook_id>/<webhook_token>", # placeholder
)

API_KEY_HEADER = "x-api-key"

# Discord embed description limit is 4096 chars; leave room for the code fence.
MAX_BODY_CHARS = 3900


def _response(status_code, body):
    return {
        "statusCode": status_code,
        "headers": {"Content-Type": "application/json"},
        "body": json.dumps(body),
    }


def _get_header(event, name):
    headers = event.get("headers") or {}
    for key, value in headers.items():
        if key.lower() == name.lower():
            return value
    return None


def _is_authorized(event):
    provided = _get_header(event, API_KEY_HEADER)
    if not provided:
        return False
    # Constant-time comparison to avoid timing attacks.
    return hmac.compare_digest(provided.encode("utf-8"), API_KEY.encode("utf-8"))


def _parse_body(event):
    body = event.get("body")
    if body is None or body == "":
        raise ValueError("Request body is empty")
    if event.get("isBase64Encoded"):
        body = base64.b64decode(body).decode("utf-8")
    return json.loads(body)


def _send_to_discord(payload):
    pretty = json.dumps(payload, indent=2, ensure_ascii=False)
    if len(pretty) > MAX_BODY_CHARS:
        pretty = pretty[:MAX_BODY_CHARS] + "\n... (truncated)"

    message = {
        "embeds": [
            {
                "title": "Webhook received",
                "description": f"```json\n{pretty}\n```",
                "color": 0x5865F2,
                "timestamp": datetime.now(timezone.utc).isoformat(),
            }
        ]
    }

    request = urllib.request.Request(
        DISCORD_WEBHOOK_URL,
        data=json.dumps(message).encode("utf-8"),
        headers={
            "Content-Type": "application/json",
            # Discord (Cloudflare) rejects the default Python-urllib user agent.
            "User-Agent": "lambda-webhook-forwarder/1.0",
        },
        method="POST",
    )
    with urllib.request.urlopen(request, timeout=10) as resp:
        return resp.status  # Discord returns 204 No Content on success


def lambda_handler(event, context):
    if not _is_authorized(event):
        headers = event.get("headers") or {}
        print(
            f"Unauthorized. Event keys: {list(event.keys())}; "
            f"header names: {list(headers.keys())}"
        )
        return _response(401, {"error": "Unauthorized"})

    try:
        payload = _parse_body(event)
    except (ValueError, UnicodeDecodeError) as exc:  # JSONDecodeError is a ValueError
        return _response(400, {"error": f"Invalid JSON body: {exc}"})

    try:
        _send_to_discord(payload)
    except urllib.error.HTTPError as exc:
        print(f"Discord returned HTTP {exc.code}: {exc.read().decode('utf-8', 'replace')}")
        return _response(502, {"error": "Failed to send notification"})
    except Exception as exc:  # noqa: BLE001
        print(f"Discord notification failed: {exc}")
        return _response(502, {"error": "Failed to send notification"})

    return _response(200, {"message": "Notification sent"})
