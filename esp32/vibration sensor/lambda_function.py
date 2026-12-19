"""
AWS Lambda webhook receiver.

Accepts a POST request, validates the `x-api-key` header, and stores the JSON
body in MongoDB. All secrets are loaded from AWS Secrets Manager.

Works behind API Gateway (REST or HTTP API) or a Lambda Function URL.

Environment variables:
    SECRET_NAME - name or ARN of the Secrets Manager secret (default: "webhook/mongodb")

The secret must be a JSON string (key/value pairs) like:
    {
        "api_key": "65abbce2-c466-4c60-9e05-b28bf9d9ec9b",
        "mongodb_uri": "mongodb+srv://<username>:<password>@<cluster-host>/?retryWrites=true&w=majority",
        "mongodb_db": "<database_name>",
        "mongodb_collection": "<collection_name>"
    }

The Lambda execution role needs `secretsmanager:GetSecretValue` on that secret.

Dependencies:
    boto3   - already included in the Lambda Python runtime
    pymongo - bundle with the deployment package or a Lambda layer
"""

import base64
import hmac
import json
import os
from datetime import datetime, timezone

import boto3
from pymongo import MongoClient

SECRET_NAME = os.environ.get("SECRET_NAME", "webhook/mongodb")
API_KEY_HEADER = "x-api-key"
REQUIRED_SECRET_KEYS = ("api_key", "mongodb_uri", "mongodb_db", "mongodb_collection")

# Cached outside the handler so warm invocations reuse them.
_secrets_client = boto3.client("secretsmanager")
_config = None
_mongo_client = None


def _get_config():
    """Fetch and cache the secret from Secrets Manager."""
    global _config
    if _config is None:
        resp = _secrets_client.get_secret_value(SecretId=SECRET_NAME)
        secret = json.loads(resp["SecretString"])
        missing = [k for k in REQUIRED_SECRET_KEYS if not secret.get(k)]
        if missing:
            raise RuntimeError(f"Secret is missing keys: {', '.join(missing)}")
        _config = secret
    return _config


def _get_collection():
    global _mongo_client
    config = _get_config()
    if _mongo_client is None:
        _mongo_client = MongoClient(
            config["mongodb_uri"], serverSelectionTimeoutMS=5000
        )
    return _mongo_client[config["mongodb_db"]][config["mongodb_collection"]]


def _response(status_code, body):
    return {
        "statusCode": status_code,
        "headers": {"Content-Type": "application/json"},
        "body": json.dumps(body),
    }


def _get_method(event):
    # HTTP API / Function URL (payload v2)
    http = event.get("requestContext", {}).get("http")
    if http and "method" in http:
        return http["method"].upper()
    # REST API (payload v1)
    return (event.get("httpMethod") or "").upper()


def _get_header(event, name):
    headers = event.get("headers") or {}
    for key, value in headers.items():
        if key.lower() == name.lower():
            return value
    return None


def _is_authorized(event, api_key):
    provided = _get_header(event, API_KEY_HEADER)
    if not provided:
        return False
    # Constant-time comparison to avoid timing attacks.
    return hmac.compare_digest(provided.encode("utf-8"), api_key.encode("utf-8"))


def _parse_body(event):
    body = event.get("body")
    if body is None or body == "":
        raise ValueError("Request body is empty")
    if event.get("isBase64Encoded"):
        body = base64.b64decode(body).decode("utf-8")
    return json.loads(body)


def lambda_handler(event, context):
    if _get_method(event) != "POST":
        return _response(405, {"error": "Method not allowed"})

    try:
        config = _get_config()
    except Exception as exc:  # noqa: BLE001
        print(f"Failed to load secret '{SECRET_NAME}': {exc}")
        return _response(500, {"error": "Server configuration error"})

    if not _is_authorized(event, config["api_key"]):
        return _response(401, {"error": "Unauthorized"})

    try:
        payload = _parse_body(event)
    except (ValueError, UnicodeDecodeError) as exc:  # JSONDecodeError is a ValueError
        return _response(400, {"error": f"Invalid JSON body: {exc}"})

    # Store arrays/scalars too by wrapping non-object payloads.
    document = payload if isinstance(payload, dict) else {"data": payload}
    document["received_at"] = datetime.now(timezone.utc)

    try:
        result = _get_collection().insert_one(document)
    except Exception as exc:  # noqa: BLE001
        print(f"MongoDB insert failed: {exc}")
        return _response(500, {"error": "Failed to store data"})

    return _response(201, {"message": "Stored", "id": str(result.inserted_id)})
