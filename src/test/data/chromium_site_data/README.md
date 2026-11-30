# Chromium site storage fixture (#644)

A profile's site storage as a real Chromium-based browser wrote it, for
`KoanImportBrowserTest` (`koan_import_browsertest.cc`): Helium 0.22.5.1
(Chromium 158.0.8127.88) under a throwaway home and profile, which visited
only `http://koan-import.test/` (a local server, mapped with
`--host-resolver-rules`). That page set:

- Local Storage: `koan-import` = `fixture-local`;
- IndexedDB: database `koan-import`, object store `store`, key `key` =
  `fixture-idb`.

Only the files a database needs are kept (`CURRENT`, the `MANIFEST`, the
log); the LevelDB `LOG` and `LOCK` files are left out (the logs hold the
folder's path). No cookies: the browser test writes its Cookies database
itself, encrypted with its test key.

To make it again: `node make_fixture.mjs <Helium AppImage, extracted> <work
folder>`, then copy the same files from `<work folder>/ud/Default`.
