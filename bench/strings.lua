local total = 0
for round = 1, 40 do
  local parts = {}
  for i = 0, 99999 do parts[#parts + 1] = "item " .. i .. ", " end
  local text = table.concat(parts)
  total = total + #text
  local words = 0
  for i = 1, #text do if text:byte(i) == 44 then words = words + 1 end end
  local pieces, from = {}, 1
  while true do
    local at = text:find(", ", from, true)
    if not at then break end
    pieces[#pieces + 1] = text:sub(from, at - 1)
    from = at + 2
  end
  pieces[#pieces + 1] = text:sub(from)
  total = total + words + #pieces
end
print(total)
