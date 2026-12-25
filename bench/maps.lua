local sum = 0
for round = 1, 20 do
  local m = {}
  for i = 0, 199999 do local k = "k" .. (i * 7 % 50000); m[k] = (m[k] or 0) + i end
  for k, v in pairs(m) do sum = sum + v end
  local n, count = {}, 0
  for i = 0, 199999 do local k = i * 7919 % 100003; local v = n[k]; if not v then count = count + 1 end; n[k] = (v or 0) + 1 end
  sum = sum + count
end
print(string.format("%d", sum))
