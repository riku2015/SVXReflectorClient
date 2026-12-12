# Contributing

1. Choose a platform from the [build guides](README.md#building-per-platform) and make sure the current implementation builds in your environment.
2. Keep the change scoped. If you change the shared protocol, audio or UI texts, also check the other affected platforms. Keep the Finnish and English text keys consistent.
3. State what you changed, which platform builds or offline tests you ran and what was left untested. Network or PTT tests are not required for an ordinary source code review.
4. Remove server addresses, callsigns, accounts, device identifiers and any secrets from reports and images. Use the reserved `.example` and `.test` names and fictitious inputs in examples. Do not attach raw logs or voice recordings.

Do not add build directories, installation packages, local settings or personal signing material. Any external component included in the code must have a compatible license and be accompanied by the notices it requires.