-- One step of the check in a real DAW, run by REAPER at start (see run.sh). Settings come from the environment:
--   DAW_MODE  create: new project with the test signal and the plug-in, parameters set, saved as DAW_OUT
--             resave: the project given on the command line is saved again as DAW_OUT
--             show:   the plug-in window is opened and stays open (for a screenshot)
--   DAW_FX    name of the plug-in as REAPER knows it, e.g. "VST3:Kern-Q"
--   DAW_SET   file with lines "parameter name=normalized value"
--   DAW_LOG   the plug-in found and every parameter that differs from 0, for comparison
local mode, out = os.getenv("DAW_MODE"), os.getenv("DAW_OUT")
local log = io.open(os.getenv("DAW_LOG"), "w")
-- the program is closed by run.sh when this file appears: its own exit may stop at a question about saving
local function quit() log:close(); io.open(os.getenv("DAW_LOG") .. ".done", "w"):close() end
local function fail(s) log:write("FAIL ", s, "\n"); quit() end

local function dump(tr)
  local ok, name = reaper.TrackFX_GetFXName(tr, 0, "")
  if not ok then return false end
  log:write("fx ", name, "\n")
  for p = 0, reaper.TrackFX_GetNumParams(tr, 0) - 1 do
    local _, n = reaper.TrackFX_GetParamName(tr, 0, p, "")
    log:write(string.format("%s=%.6f\n", n, reaper.TrackFX_GetParamNormalized(tr, 0, p)))
  end
  return true
end

local function create()
  reaper.InsertTrackAtIndex(0, false)
  local tr = reaper.GetTrack(0, 0)
  reaper.SetOnlyTrackSelected(tr)
  reaper.SetEditCurPos(0, false, false)
  reaper.InsertMedia(os.getenv("DAW_WAV"), 0)
  if reaper.CountTrackMediaItems(tr) ~= 1 then return fail("the test signal is not in the project") end
  local fx = reaper.TrackFX_AddByName(tr, os.getenv("DAW_FX"), false, -1)
  if fx < 0 then return fail("plug-in not found: " .. os.getenv("DAW_FX")) end
  local want = {}
  for l in io.lines(os.getenv("DAW_SET")) do
    local k, v = l:match("^(.-)=([%d%.]+)")
    if k then want[k] = tonumber(v) end
  end
  for p = 0, reaper.TrackFX_GetNumParams(tr, 0) - 1 do
    local _, n = reaper.TrackFX_GetParamName(tr, 0, p, "")
    if want[n] then reaper.TrackFX_SetParamNormalized(tr, 0, p, want[n]); want[n] = nil end
  end
  for k in pairs(want) do return fail("no parameter " .. k) end
  local set = reaper.GetSetProjectInfo
  set(0, "PROJECT_SRATE", 48000, true); set(0, "PROJECT_SRATE_USE", 1, true)
  set(0, "RENDER_SRATE", 48000, true); set(0, "RENDER_CHANNELS", 2, true)
  set(0, "RENDER_SETTINGS", 0, true); set(0, "RENDER_BOUNDSFLAG", 1, true); set(0, "RENDER_DITHER", 0, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAA==", true)   -- WAV, 32-bit float
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", "out", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", "$project", true)
end

local t0
local function step()
  -- a moment for the plug-in to take the values before they are read back and saved
  if reaper.time_precise() - t0 < 2 then return reaper.defer(step) end
  local tr = reaper.GetTrack(0, 0)
  if not tr or not dump(tr) then return fail("the project has no plug-in") end
  if mode == "show" then
    reaper.TrackFX_Show(tr, 0, 3)
    log:write("shown\n"); log:flush()
    return
  end
  reaper.Main_SaveProjectEx(0, out, 0)
  quit()
end
local failed = mode == "create" and create()
t0 = reaper.time_precise()
reaper.defer(step)
