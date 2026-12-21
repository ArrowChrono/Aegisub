-- Trusted style callbacks for the VSFilterMod renderer controls.
function ass_core_size() return {style = {fs = 60}} end
function fs20() return {style = {fs = 70}} end
function font() return {style = {fs = 70}} end
function pos() return {style = {fs = 60}} end
function ass_core_clock(event)
    if event.length ~= 2000 then return {style = {fs = 30}} end
    return {style = {fs = event.time < 1000 and 60 or 70}}
end
