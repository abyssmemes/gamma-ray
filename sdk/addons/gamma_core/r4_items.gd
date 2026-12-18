extends RefCounted

# Both marker and inventory creation go through the same list of xrGame classes.
const VALIDATE := """
local ini = system_ini()
if not ini:section_exist(section) or not ini:line_exist(section,'class') then error('Invalid section') end
local cls = ini:r_string(section,'class')
local firearms = {WP_AK74=true,WP_ASHTG=true,WP_BM16=true,WP_GROZA=true,WP_HPSA=true,
                  WP_LR300=true,WP_PM=true,WP_SVD=true,WP_SVU=true,WP_VAL=true}
local function validate_item()
    if cls~='S_FOOD' and cls~='AMMO_S' and not firearms[cls] then error('Unsupported item class') end
    if not ini:line_exist(section,'visual') then error('Missing visual') end
    if firearms[cls] and (not ini:line_exist(section,'ammo_class') or not ini:line_exist(section,'ammo_mag_size')) then
        error('Incomplete weapon section')
    end
end
"""
