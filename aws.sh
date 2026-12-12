#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
EXPECTED_ACCOUNT_ID="REDACTED-ACCOUNT-ID"

export AWS_CONFIG_FILE="$PROJECT_DIR/.aws/config"
export AWS_SHARED_CREDENTIALS_FILE="$PROJECT_DIR/.aws/credentials"
export AWS_PROFILE="qnx-substation"
export AWS_DEFAULT_PROFILE="qnx-substation"
unset AWS_ACCESS_KEY_ID AWS_SECRET_ACCESS_KEY AWS_SESSION_TOKEN AWS_ROLE_ARN AWS_WEB_IDENTITY_TOKEN_FILE

actual_account="$(aws sts get-caller-identity --query Account --output text)"
if [[ "$actual_account" != "$EXPECTED_ACCOUNT_ID" ]]; then
  printf 'Refusing AWS command: profile resolved to account %s; expected %s.\n' "$actual_account" "$EXPECTED_ACCOUNT_ID" >&2
  exit 64
fi

exec aws "$@"
