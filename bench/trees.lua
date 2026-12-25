local function make(d) if d == 0 then return {} end; return { make(d - 1), make(d - 1) } end
local function check(t) if t[1] then return 1 + check(t[1]) + check(t[2]) end; return 1 end
local max = 16
print("stretch " .. check(make(max + 1)))
local long = make(max)
for d = 4, max, 2 do
  local rounds = 2 ^ (max - d + 4)
  local sum = 0
  for i = 1, rounds do sum = sum + check(make(d)) end
  print(rounds .. " trees of depth " .. d .. ": " .. sum)
end
print("long " .. check(long))
