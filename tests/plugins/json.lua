local t = studio.json.decode('{"a": [1, 2.5, "x"], "b": {"c": true, "d": null}}')
print(t.a[1], math.type(t.a[1]), t.a[2], t.a[3], t.b.c, t.b.d)
print(studio.json.encode(t))
print(studio.json.encode("hi"), studio.json.encode({}), studio.json.encode({{k = 1}}))
print(studio.json.decode("7"), (studio.json.decode("{oops")))
local me = {} me[1] = me
print(pcall(studio.json.encode, me))
print(pcall(studio.json.encode, {print}))
print(pcall(studio.json.encode, {[2.5] = 1}))
