---
type: Mistake
title: A Worker rejected a Fetch redirect mode at runtime
description: Wrangler type checking accepted a redirect mode that the configured Worker rejected.
tags: [mcp, code-mode, cloudflare]
status: stable
generated: { by: codex/gpt-6, at: 2026-12-05 }
---

# A Worker rejected a Fetch redirect mode at runtime

The local Code Mode bridge used `redirect: "error"` for its authenticated
Astra request. Type checking passed, but the pinned Worker runtime rejected
the mode without the `fetch_redirect_error` compatibility flag.

Use `redirect: "manual"` and reject non-success statuses before reading the
upstream result. This keeps redirects from forwarding the bearer token and
works with the configured runtime. Test credentialed requests against a live
upstream after building and type checking the Worker.
