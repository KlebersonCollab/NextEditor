# Proposal: phase4_ai-services

## Why
The keys and the credit of many AI services are spread over .env files of many projects, and each change of service when a credit ends is done by hand.

## What Changes
Keys, order by kind of work, change when a credit ends, jobs, tools for every session, import and page, as in docs/specs/ai-services.md. Owns src/nexthost/services/, src/services_page/, src/platform/web_send.*, tests/test_services.py and tests/fake_services.py. Items 1 to 3 need nothing of phase4_host-base; the rest needs its first commit. The facts of each service that are not confirmed are tried by hand with the operator before its adapter.

## Impact
- Affected specs: none
- Affected code: none
- Breaking change: NO
- User benefit: none
