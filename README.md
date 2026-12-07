Requires Node.js >=22 and Chrome/Chromium. Set CHROME_BIN if necessary. No npm installation.
Run `node task_support/run.mjs baseline`, then implement the requested changes and run `node task_support/run.mjs target`.
The runner uses a fresh browser profile, allows page requests only to its temporary loopback server, and checks actual assertion counts. Synthetic DOM events exercise production listeners; native OS IME compatibility is outside this replay.
