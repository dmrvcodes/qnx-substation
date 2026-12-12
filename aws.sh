#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
EXPECTED_ACCOUNT_FILE="$PROJECT_DIR/.aws/account-id"

export AWS_CONFIG_FILE="$PROJECT_DIR/.aws/config"
export AWS_SHARED_CREDENTIALS_FILE="$PROJECT_DIR/.aws/credentials"
export AWS_PROFILE="qnx-substation"
export AWS_DEFAULT_PROFILE="qnx-substation"
unset AWS_ACCESS_KEY_ID AWS_SECRET_ACCESS_KEY AWS_SESSION_TOKEN AWS_ROLE_ARN AWS_WEB_IDENTITY_TOKEN_FILE

actual_account="$(aws sts get-caller-identity --query Account --output text)"
if [[ ! -f "$EXPECTED_ACCOUNT_FILE" ]]; then
  printf 'Refusing AWS command: create %s with the expected 12-digit account ID.\n' "$EXPECTED_ACCOUNT_FILE" >&2
  exit 64
fi
expected_account="$(tr -d '[:space:]' < "$EXPECTED_ACCOUNT_FILE")"
if [[ ! "$expected_account" =~ ^[0-9]{12}$ || "$actual_account" != "$expected_account" ]]; then
  printf 'Refusing AWS command: configured account does not match the active credentials.\n' >&2
  exit 64
fi

exec aws "$@"
