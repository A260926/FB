---
"single-spa": minor
---

Add `retryApplication(appName)` for recovering a registered application whose mount promise rejected and whose compensatory cleanup of the application and all child parcels succeeded. The same registry entry is recovered by re-invoking its original loader; concurrent callers share one retry round; routing state at loader completion decides whether bootstrap/mount run; unregistering during a retry cancels waiters and isolates late results from same-name re-registrations.
