// luacheck.cpp — syntax checks with the device's Lua (os/third_party/lua).
#include "luacheck.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

QString luaSyntaxError(const QByteArray &source, const QString &chunkName)
{
    lua_State *L = luaL_newstate();
    if (!L) {
        return QStringLiteral("out of memory");
    }
    QByteArray name = "@" + chunkName.toUtf8();
    QByteArray src = source;
    if (src.startsWith("\xEF\xBB\xBF")) {
        src.remove(0, 3); // a UTF-8 BOM, which the device skips too
    }
    QString err;
    if (luaL_loadbufferx(L, src.constData(), (size_t)src.size(), name.constData(), "t") != LUA_OK) {
        err = QString::fromUtf8(lua_tostring(L, -1));
    }
    lua_close(L);
    return err;
}
