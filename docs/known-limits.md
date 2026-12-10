# Known limits

- Lectern is developed and tested on Linux under Wayland. Other systems are untested.
- Reading aloud needs a speech engine from your system. See [Build, install and run](building.md#reading-aloud-needs-a-voice).
- Annotations are saved as standard PDF annotation objects. Lectern does not write a
  pre-drawn appearance for each one, so a reader that cannot draw annotations itself may not
  show them.
- Signature checking has been compared with OpenSSL in both directions. Lectern verifies PDFs
  signed by OpenSSL alone, and OpenSSL verifies Lectern's signatures. It has not been compared
  with Adobe Acrobat or any other PDF application, and trust has been tested only with a test
  certificate authority, not with real ones. A certificate is checked against today's date and
  no revocation list is fetched, so a signature made with a certificate that has since expired
  shows as expired.
- Comparison treats a word that is hyphenated across two lines as two words.
- Selection assumes left-to-right text.
- A plugin is stopped half a second into a call, before its next Lua instruction. An instruction
  or a library call that is already running finishes first. The slowest found takes a third of
  a second, so the window can wait up to about 0.85 s. Plugins have no coroutines.
- In a mind map with more than 600 nodes, "Unfold" opens one more level per press.
- A notice at the bottom of the window can cover a control there for a few seconds. In a narrow
  window this is easier to meet.
- The automated scenarios feed touchpad swipes and pinches to the window as synthetic events.
  They do not drive a real touchpad or the system's file dialogs.
