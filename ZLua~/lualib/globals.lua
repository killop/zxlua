local _traceback = debug and debug.traceback
local _tostring = tostring

function __zluaErrorHandler(err)
    local tb = _traceback or (debug and debug.traceback)
    if tb then
        return tb(err, 2)
    end
    local ts = _tostring or tostring
    return ts and ts(err) or err
end
