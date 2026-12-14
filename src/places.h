// places.h: where the files Studio reads while it runs are: the OS's SDK, guide and examples, and
// Studio's own starters, lessons and plugins. A downloaded Studio has them in its share folder
// (packaging/files.sh); one built from source reads them where they were when it was built.
#pragma once

#include <QString>

// Once, after the application object and its names are set and before anything below: an AppImage is
// at another place each time it runs and can't be written to, so its files are copied to the user's
// data folder when they are not those of this version.
void placesInit();
QString osDir();     // .../os, with sdk/, tools/, tests/ui/
QString studioDir(); // .../ with starters/, lessons/, plugins/
// The share folder a program in `exeDir` was packaged with, or empty.
QString shareDirOf(const QString &exeDir);
// `to` becomes a copy of `from`, unless its made-from.txt is the same already. False: it can't be written.
bool refreshCopy(const QString &from, const QString &to);
