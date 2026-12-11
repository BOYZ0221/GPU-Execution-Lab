# Security and experiment safety

Use bounded synthetic workloads and leave system recovery protections enabled. The default worker has a time limit, and GPU fences use shorter per-wait limits. ETW capture uses the caller's permissions. If session access is denied, the tool reports SKIP.

Discuss publication of a potential security issue privately with project maintainers through a channel they confirm before sharing technical details. Avoid placing raw ETLs, device identifiers, credentials, or diagnostic originals in public issues. A public reporting contact can be enabled when repository ownership is confirmed.
