local function iterate(cx, cy, limit)
  local x, y = 0.0, 0.0
  for i = 0, limit - 1 do
    local xx, yy = x * x, y * y
    if xx + yy > 4.0 then return i end
    y = 2.0 * x * y + cy
    x = xx - yy + cx
  end
  return limit
end
local size, sum = 1200, 0
for py = 0, size - 1 do
  for px = 0, size - 1 do sum = sum + iterate(px / size * 3.0 - 2.0, py / size * 2.0 - 1.0, 200) end
end
print(sum)
