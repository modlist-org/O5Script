local function matgen(n)
  local m, t = {}, 1.0 / n / n
  for i = 0, n - 1 do local row = {}; for j = 0, n - 1 do row[j + 1] = t * (i - j) * (i + j) end; m[i + 1] = row end
  return m
end
local function matmul(a, b, n)
  local c = {}
  for j = 1, n do local row = {}; for i = 1, n do row[i] = b[i][j] end; c[j] = row end
  local d = {}
  for i = 1, n do
    local row, x = {}, a[i]
    for j = 1, n do
      local y, s = c[j], 0
      for k = 1, n do s = s + x[k] * y[k] end
      row[j] = s
    end
    d[i] = row
  end
  return d
end
local n = 700
local d = matmul(matgen(n), matgen(n), n)
print(string.format("%.6f", d[n / 2 + 1][n / 2 + 1]))
