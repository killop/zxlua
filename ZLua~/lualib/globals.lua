local _traceback = debug and debug.traceback
local _tostring = tostring

function __zluaErrorHandler(err)
    if _traceback then
        return _traceback(err, 2)
    end
    return _tostring(err)
end
