local Vec = {}
Vec.__index = Vec
local function new(x, y, z) return setmetatable({ x = x, y = y, z = z }, Vec) end
function Vec:add(o) return new(self.x + o.x, self.y + o.y, self.z + o.z) end
function Vec:scale(k) return new(self.x * k, self.y * k, self.z * k) end
function Vec:dot(o) return self.x * o.x + self.y * o.y + self.z * o.z end
local function run(n)
  local p, v, e = new(0, 0, 0), new(1, 0.5, 0.25), 0
  for i = 1, n do
    p = p:add(v:scale(0.001))
    if p:dot(p) > 100 then v = v:scale(-1) end
    e = e + p:dot(v)
  end
  return e
end
print(string.format("%.3f", run(100000000)))
