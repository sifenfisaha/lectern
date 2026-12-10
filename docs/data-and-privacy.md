# Your data and privacy

| What | Where |
|---|---|
| Highlights, drawings and notes | Inside each PDF, as standard annotations |
| Library, reading history, flashcards, settings | `~/.local/share/Lectern/lectern.db` |
| One copy of each PDF as it was before Lectern first changed it | `~/.local/share/Lectern/backups/` |
| Your signing identities | `~/.local/share/Lectern/identities/` |
| Your plugins | `~/.local/share/Lectern/plugins/` |
| Thumbnails and recognised text | `~/.cache/Lectern/`. Safe to delete |

Lectern itself makes no network connections, and its interface refuses any that a document or
a plugin asks for. A web link in a PDF or in a plugin's panel opens in your browser when you
click it. Hover over a link in a PDF to see where it leads first.

Your annotations carry no author name unless you set one in Settings.
