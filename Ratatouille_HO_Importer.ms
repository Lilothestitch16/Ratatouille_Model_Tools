/*
	Ratatouille (Xbox 360) .ho importer for 3ds Max
	Imports models, skeletons, animations, skin weights, UVs, the game's own normals and textures.

	Install: Scripting > Run Script... and pick this file (or drop it onto a viewport).
	Works on the archive directly; no other program is needed.  Written for 3ds Max 2012 and later.
*/

global rho_file, rho_path, rho_index, rho_aType, rho_aOff, rho_aSize, rho_aKey, rho_names
global rho_models, rho_shown, rho_texDir, rho_texKeys, rho_texVals, rho_matKeys, rho_matVals, rho_scale, rho_warn, rho_rollout
global rho_optTex, rho_optSkin, rho_optNormals, rho_optColors, rho_optRoot, rho_rigs, rho_clips

if heapSize < 200000000 do heapSize = 200000000

-- ---------------------------------------------------------------- big-endian reading
fn rho_long f = (
	local v = readLong f #signed
	bit.swapBytes (bit.swapBytes v 1 4) 2 3
)
fn rho_short f = (
	local v = readShort f #unsigned
	(bit.and (bit.shift v 8) 0xFF00) + (bit.and (bit.shift v (-8)) 0xFF)
)
fn rho_float f = bit.intAsFloat (rho_long f)
fn rho_byte f = readByte f #unsigned
fn rho_key f = (
	local hi = rho_long f
	local lo = rho_long f
	(hi as string) + "_" + (lo as string)
)
fn rho_seek f pos = fseek f pos #seek_set
fn rho_half h = (
	local e = bit.and (bit.shift h (-10)) 31
	local m = bit.and h 1023
	local v = 0.0
	if e == 0 then v = (m as float) / 16777216.0
	else if e < 31 do v = ((m + 1024) as float) * (pow 2.0 (e - 25))
	if h > 32767 do v = -v
	v
)
fn rho_bits u shiftBy width = (
	local v = bit.and (bit.shift u (-shiftBy)) ((bit.shift 1 width) - 1)
	if v >= (bit.shift 1 (width - 1)) do v -= (bit.shift 1 width)
	(v as float) / ((bit.shift 1 (width - 1)) - 1)
)
fn rho_unit v = (
	local l = length v
	if l > 0.000001 then v / l else [0,0,1]
)
-- game space is Y-up, Max is Z-up
fn rho_cv v = [v.x, -v.z, v.y]
fn rho_normal11 u = rho_cv (rho_unit [rho_bits u 0 11, rho_bits u 11 11, rho_bits u 22 10])
fn rho_normal10 u = rho_cv (rho_unit [rho_bits u 0 10, rho_bits u 10 10, rho_bits u 20 10])

-- ---------------------------------------------------------------- archive
fn rho_find akey = (
	if rho_index.ContainsKey akey then rho_index.Item[akey] else 0
)
fn rho_at i pos = rho_seek rho_file (rho_aOff[i] + pos)

fn rho_open filename = (
	if rho_file != undefined do (
		try (fclose rho_file) catch ()
		rho_file = undefined
	)
	local f = fopen filename "rb"
	if f == undefined do throw ("Cannot open " + filename)
	rho_file = f
	rho_path = filename
	rho_index = dotNetObject "System.Collections.Hashtable"
	rho_names = dotNetObject "System.Collections.Hashtable"
	rho_aType = #()
	rho_aOff = #()
	rho_aSize = #()
	rho_aKey = #()
	-- .NET tables only take plain values; materials and arrays are kept in ordinary arrays
	rho_texKeys = #()
	rho_texVals = #()
	rho_matKeys = #()
	rho_matVals = #()
	rho_warn = #()
	if (rho_long f) != 1212498458 do throw "This is not an Xbox 360 .ho archive."
	rho_seek f 0x83C
	local base = (rho_long f) * 2048
	rho_seek f base
	if (rho_long f) != 1397048148 do throw "The archive's section directory was not found."
	local layerCount = rho_long f
	-- asset types that matter for models; everything else is skipped
	local wanted = #(-1518296760, -1955969773, 439083422, 1367287305, -1302649774, -1840087988, -374721278, 1303811902, -1009816539, -533909103, 1143579, -1353883103, -1654696689, -1693131404, 1636349426, 160305452)
	for i = 0 to (layerCount - 1) do (
		rho_seek f (base + 0x20 + 64 * i + 28)
		local ofs = (rho_long f) * 2048
		rho_seek f (base + 0x20 + 64 * i + 56)
		local sub = base + (rho_long f)
		rho_seek f sub
		local tag = rho_long f
		local tagSize = rho_long f
		local cnt = rho_long f
		local extra = rho_long f
		if tag == 1347636224 then (
			local parts = #()
			for k = 1 to cnt do (
				local kind = rho_long f
				local start = rho_long f
				rho_long f
				rho_long f
				if kind == 0 do append parts start
			)
			for start in parts do (
				rho_seek f (ofs + start)
				local num = rho_long f
				rho_seek f (ofs + start + 0x20)
				for j = 1 to num do (
					rho_long f
					local rel = rho_long f
					local siz = rho_long f
					rho_long f
					local akey = rho_key f
					local typ = rho_long f
					rho_long f
					if (findItem wanted typ) != 0 and not (rho_index.ContainsKey akey) do (
						append rho_aType typ
						append rho_aOff (ofs + rel)
						append rho_aSize siz
						append rho_aKey akey
						rho_index.Add akey rho_aType.count
					)
				)
			)
		)
		else if tag == 1347636292 do (
			rho_seek f ofs
			local sizes = for j = 1 to cnt collect (rho_long f)
			local q = ofs + extra
			for z in sizes do (
				rho_seek f q
				local akey = rho_key f
				if (rho_index.ContainsKey akey) and not (rho_names.ContainsKey akey) do (
					rho_seek f (q + 32)
					rho_names.Add akey (readString f)
				)
				q += z
			)
		)
	)
	rho_models = for i = 1 to rho_aType.count where rho_aType[i] == -1518296760 collect i
	rho_models.count
)
fn rho_name i = (
	if rho_names.ContainsKey rho_aKey[i] then rho_names.Item[rho_aKey[i]] else ("asset_" + rho_aKey[i])
)
fn rho_safe s = (
	local r = ""
	for i = 1 to s.count do (
		local c = s[i]
		if (findString "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-" (toUpper c)) != undefined then r += c else r += "_"
	)
	r
)

-- ---------------------------------------------------------------- textures (written as .dds)
fn rho_tiled x y width lb = (
	local aw = bit.and (width + 31) (-32)
	local macro = bit.shift ((bit.shift x (-5)) + (bit.shift y (-5)) * (bit.shift aw (-5))) (lb + 7)
	local micro = bit.shift ((bit.and x 7) + (bit.shift (bit.and y 6) 2)) lb
	local ofs = macro + (bit.shift (bit.and micro (-16)) 1) + (bit.and micro 15) + (bit.shift (bit.and y 8) (3 + lb)) + (bit.shift (bit.and y 1) 4)
	local r = (bit.shift (bit.and ofs (-512)) 3) + (bit.shift (bit.and ofs 448) 2) + (bit.and ofs 63) + (bit.shift (bit.and y 16) 7)
	r += bit.shift (bit.and ((bit.shift (bit.and y 8) (-2)) + (bit.shift x (-3))) 3) 6
	bit.shift r (-lb)
)
fn rho_swap16 v = bit.swapBytes (bit.swapBytes v 1 2) 3 4
fn rho_reverse v = bit.swapBytes (bit.swapBytes v 1 4) 2 3

-- looks at the alpha of a DXT5 .dds: 0 = opaque all over, 1 = cut-out or blend, 2 = no opaque texel (a mask, unless the material blends)
fn rho_alphaKind ddsName blocks = (
	local g = fopen ddsName "rb"
	if g == undefined then 0
	else (
		local stp = amax 1 (blocks / 4096)
		local holes = 0
		local solid = 0
		local total = 0
		for b = 0 to (blocks - 1) by stp do (
			fseek g (128 + 16 * b) #seek_set
			local a0 = readByte g #unsigned
			local a1 = readByte g #unsigned
			local lo = 0
			local hi = 0
			for k = 0 to 2 do lo += bit.shift (readByte g #unsigned) (8 * k)
			for k = 0 to 2 do hi += bit.shift (readByte g #unsigned) (8 * k)
			total += 16
			if lo == 0 and hi == 0 then (
				if a0 < 240 do holes += 16
				if a0 >= 200 do solid += 16
			)
			else (
				local lev = #(a0, a1)
				if a0 > a1 then (for k = 1 to 6 do append lev (((7 - k) * a0 + k * a1) / 7))
				else (
					for k = 1 to 4 do append lev (((5 - k) * a0 + k * a1) / 5)
					append lev 0
					append lev 255
				)
				for part in #(lo, hi) do for k = 0 to 7 do (
					local v = lev[(bit.and (bit.shift part (-3 * k)) 7) + 1]
					if v < 240 do holes += 1
					if v >= 200 do solid += 1
				)
			)
		)
		fclose g
		if holes * 500 <= total then 0 else if solid * 500 <= total then 2 else 1
	)
)

-- returns #(file name, kind of alpha) or undefined
fn rho_texture akey = (
	local known = findItem rho_texKeys akey
	if known != 0 then rho_texVals[known]
	else (
		local result = undefined
		local i = rho_find akey
		if i != 0 do (
			local f = rho_file
			rho_at i 0
			local img = rho_find (rho_key f)
			rho_at i 0x24
			local w = for k = 1 to 6 collect (rho_long f)
			local fmt = bit.and w[2] 63
			local wid = (bit.and w[3] 0x1FFF) + 1
			local hei = (bit.and (bit.shift w[3] (-13)) 0x1FFF) + 1
			local pitch = (bit.and (bit.shift w[1] (-22)) 0x1FF) * 32
			local isPacked = (bit.and (bit.shift w[6] (-11)) 1) == 1
			if img != 0 and (fmt == 18 or fmt == 20) then (
				local outName = rho_texDir + (rho_safe (rho_name i)) + ".dds"
				local bpb = if fmt == 18 then 8 else 16
				local lb = if fmt == 18 then 3 else 4
				if not (doesFileExist outName) do (
					makeDir rho_texDir all:true
					local bw = (wid + 3) / 4
					local bh = (hei + 3) / 4
					local pw = amax (pitch / 4) (bit.and (bw + 31) (-32))
					local ox = 0
					local oy = 0
					if isPacked and (amin wid hei) <= 16 do (
						if wid > hei then oy = 4 else ox = 4
					)
					local g = fopen outName "wb"
					if g == undefined do throw ("Cannot write " + outName)
					local fourcc = if fmt == 18 then 827611204 else 894720068
					local head = #(542327876, 124, 0x81007, hei, wid, bw * bh * bpb, 0, 0)
					for k = 1 to 11 do append head 0
					join head #(32, 4, fourcc, 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0)
					for v in head do writeLong g v
					local src = rho_aOff[img]
					local limit = rho_aSize[img]
					-- the game stores the bottom row first, .dds wants the top row first: flip rows and the rows inside each block
					for y = (bh - 1) to 0 by -1 do (
						for x = 0 to (bw - 1) do (
							local p = (rho_tiled (x + ox) (y + oy) pw lb) * bpb
							if p + bpb > limit do p = 0
							rho_seek f (src + p)
							if fmt == 20 do (
								local a1 = rho_swap16 (readLong f #signed)
								local a2 = rho_swap16 (readLong f #signed)
								local lo = (bit.and (bit.shift a1 (-16)) 0xFFFF) + (bit.shift (bit.and a2 0xFF) 16)
								local hi = bit.and (bit.shift a2 (-8)) 0xFFFFFF
								local nlo = (bit.shift hi (-12)) + (bit.shift (bit.and hi 0xFFF) 12)
								local nhi = (bit.shift lo (-12)) + (bit.shift (bit.and lo 0xFFF) 12)
								writeLong g (bit.or (bit.and a1 0xFFFF) (bit.shift (bit.and nlo 0xFFFF) 16))
								writeLong g (bit.or (bit.shift nlo (-16)) (bit.shift nhi 8))
							)
							local c1 = readLong f #signed
							local c2 = readLong f #signed
							writeLong g (rho_swap16 c1)
							writeLong g (rho_reverse (rho_swap16 c2))
						)
					)
					fclose g
				)
				result = #(outName, if fmt == 20 then rho_alphaKind outName (((wid + 3) / 4) * ((hei + 3) / 4)) else 0)
			)
			else append rho_warn ("Texture " + (rho_name i) + " uses an unsupported format and was skipped.")
		)
		append rho_texKeys akey
		append rho_texVals result
		result
	)
)

-- ---------------------------------------------------------------- materials
fn rho_effectString eff pos = (
	rho_at eff pos
	readString rho_file
)
fn rho_material akey = (
	local known = findItem rho_matKeys akey
	if known != 0 then rho_matVals[known]
	else (
		local f = rho_file
		local i = rho_find akey
		rho_at i 0
		local eff = rho_find (rho_key f)
		local blends = (rho_key f) != "0_0"
		rho_at i 0x14
		local cnt = rho_byte f
		rho_at i 0x18
		local prm = for k = 1 to cnt collect (
			local typ = rho_byte f
			local sem = rho_byte f
			local num = rho_short f
			local ofs = rho_long f
			#(typ, sem, num, ofs)
		)
		rho_at eff 0
		local ptab = rho_long f
		local pcnt = rho_byte f
		local texName = #()
		local texKey = #()
		local specLevel = 0.5
		local gloss = 20.0
		local bump = 1.0
		for k = 1 to cnt do (
			local pname = "param"
			if k <= pcnt do (
				rho_at eff (ptab + 12 * (k - 1))
				local no = rho_long f
				pname = rho_effectString eff no
			)
			if prm[k][1] == 3 then (
				rho_at i (prm[k][4] + 8)
				append texName pname
				append texKey (rho_key f)
			)
			else (
				rho_at i prm[k][4]
				if pname == "specular" and prm[k][3] >= 2 then (
					gloss = rho_float f
					specLevel = rho_float f
				)
				else if pname == "bumpDepth" do bump = rho_float f
			)
		)
		local di = findItem texName "diffuseMap"
		if di == 0 do di = findItem texName "FurColor"
		if di == 0 do di = findItem texName "sampDiffuse"
		local mname = "Material_" + akey
		if di != 0 do (
			local ti = rho_find texKey[di]
			if ti != 0 do mname = rho_name ti
		)
		local mtl = standardMaterial name:mname
		mtl.glossiness = amin 100 (gloss / 2.0)
		mtl.specularLevel = amin 100 (specLevel * 40.0)
		if rho_optTex do (
			for k = 1 to texName.count do (
				local isDiffuse = k == di
				if isDiffuse or texName[k] == "normalMap" or texName[k] == "specularMap" do (
					local t = rho_texture texKey[k]
					if t != undefined do (
						if isDiffuse then (
							mtl.diffuseMap = bitmapTexture filename:t[1] name:(getFilenameFile t[1])
							mtl.diffuseMapEnable = true
							if t[2] == 1 or (t[2] == 2 and blends) do (
								local om = bitmapTexture filename:t[1] name:((getFilenameFile t[1]) + "_alpha")
								om.monoOutput = 1
								om.rgbOutput = 1
								mtl.opacityMap = om
								mtl.opacityMapEnable = true
								mtl.twoSided = true
							)
							showTextureMap mtl mtl.diffuseMap true
						)
						else (
							local bmt = bitmapTexture filename:t[1] name:(getFilenameFile t[1])
							-- data textures must not be gamma corrected; older versions of Max do not know the option
							try (bmt.bitmap = openBitmap t[1] gamma:1.0) catch ()
							if texName[k] == "specularMap" then (
								mtl.specularMap = bmt
								mtl.specularMapEnable = true
							)
							else (
								local nb = normal_bump()
								nb.normal_map = bmt
								nb.mult_spin = bump
								nb.flipgreen = true		-- green is up in the game, Max expects down
								mtl.bumpMap = nb
								mtl.bumpMapEnable = true
								mtl.bumpMapAmount = 100
							)
						)
					)
				)
			)
		)
		append rho_matKeys akey
		append rho_matVals mtl
		mtl
	)
)

-- ---------------------------------------------------------------- geometry
-- returns #(positions, faces, normals, uv1, uv2, colours, joints, weights, material key)
fn rho_geometry gi = (
	local f = rho_file
	rho_at gi 0
	local matKey = rho_key f
	local ib = rho_find (rho_key f)
	rho_at gi 0x3C
	local ni = rho_short f
	local nv = rho_short f
	rho_at gi 0x45
	local ns = rho_byte f
	rho_at gi 0x50
	local ps = rho_long f
	local pm = rho_long f
	local streamKey = #()
	local streamStride = #()
	for k = 0 to (ns - 1) do (
		rho_at gi (ps + 16 * k)
		append streamKey (rho_key f)
		append streamStride (rho_byte f)
	)
	local isSkin = rho_aType[gi] == 439083422
	local cpu = false
	local cpuTan = false
	if isSkin do for k = 1 to ns where streamKey[k] == "0_0" do (
		cpu = true
		if streamStride[k] >= 8 do cpuTan = true
	)

	-- triangle strip with 0xFFFF restarts
	local tris = #()
	rho_at ib 0
	local idx = for k = 1 to ni collect (rho_short f)
	local odd = false
	for k = 1 to (ni - 2) do (
		local a = idx[k]
		local b = idx[k + 1]
		local c = idx[k + 2]
		if a == 0xFFFF then odd = false
		else (
			if b != 0xFFFF and c != 0xFFFF and a != b and b != c and a != c do (
				if odd then append tris [b + 1, a + 1, c + 1] else append tris [a + 1, b + 1, c + 1]
			)
			odd = not odd
		)
	)

	-- vertex layout: union of the elements used by all shader passes, #(stream, offset, type, usage)
	local els = #()
	local seen = #()
	local mi = rho_find matKey
	rho_at mi 0
	local eff = rho_find (rho_key f)
	rho_at eff 0x1E
	local nsh = rho_short f
	local mpos = pm
	for s = 0 to (nsh - 1) do (
		rho_at eff (0x28 + 32 * s)
		local prog = rho_find (rho_key f)
		rho_at prog 0x10
		local vd = rho_find (rho_key f)
		rho_at vd 0
		local ne = rho_byte f
		local nst = rho_byte f
		local raw = for k = 1 to (5 * ne) collect (rho_byte f)
		rho_at gi mpos
		local smap = for k = 1 to nst collect (rho_byte f)
		for k = 0 to (ne - 1) do (
			local st = smap[raw[5 * k + 1] + 1]
			local eo = raw[5 * k + 2]
			local tagv = st * 256 + eo
			if (findItem seen tagv) == 0 do (
				append seen tagv
				append els #(st, eo, raw[5 * k + 5], raw[5 * k + 3])
			)
		)
		mpos += nst
	)

	local pos = #()
	local nrm = #()
	local uv1 = #()
	local uv2 = #()
	local cols = #()
	local jnt = #()
	local wgt = #()
	local byteSets = #()
	local gotN = false
	for si = 0 to (ns - 1) where streamKey[si + 1] != "0_0" and not (cpu and si == 0) do (
		local mine = #()
		for eo = 0 to (streamStride[si + 1] - 1) do for e in els where e[1] == si and e[2] == eo do append mine e
		local words = streamStride[si + 1] / 4
		local plan = #()		-- #(word index, action)
		for e in mine do (
			local wi = e[2] / 4 + 1
			case e[3] of (
				2: append plan #(wi, 1)
				43: (if not gotN do append plan #(wi, 2); gotN = true)
				44: (if not gotN do append plan #(wi, 3); gotN = true)
				15: (if uv1.count == 0 and (for q in plan where q[2] == 4 collect q).count == 0 then append plan #(wi, 4) else append plan #(wi, 5))
				4: append plan #(wi, 6)
				3: append plan #(wi, 7)
				8: append plan #(wi, 8)
				default: ()
			)
		)
		local sb = rho_find streamKey[si + 1]
		rho_at sb 0
		local bytesHere = (for q in plan where q[2] == 8 collect q[1])
		local bs1 = #()
		local bs2 = #()
		for v = 1 to nv do (
			local w = for k = 1 to words collect (rho_long f)
			for q in plan do (
				local u = w[q[1]]
				case q[2] of (
					1: append pos (rho_cv [bit.intAsFloat u, bit.intAsFloat w[q[1] + 1], bit.intAsFloat w[q[1] + 2]])
					2: append nrm (rho_normal11 u)
					3: append nrm (rho_normal10 u)
					4: append uv1 [rho_half (bit.and (bit.shift u (-16)) 0xFFFF), rho_half (bit.and u 0xFFFF), 0]
					5: append uv2 [rho_half (bit.and (bit.shift u (-16)) 0xFFFF), rho_half (bit.and u 0xFFFF), 0]
					6: append cols ([bit.and (bit.shift u (-16)) 255, bit.and (bit.shift u (-8)) 255, bit.and u 255] / 255.0)
					7: append cols [bit.intAsFloat u, bit.intAsFloat w[q[1] + 1], bit.intAsFloat w[q[1] + 2]]
					default: ()
				)
			)
			if bytesHere.count > 0 do append bs1 w[bytesHere[1]]
			if bytesHere.count > 1 do append bs2 w[bytesHere[2]]
		)
		if bs1.count > 0 do append byteSets bs1
		if bs2.count > 0 do append byteSets bs2
	)
	if cpu then (
		-- fur characters: blocks of four vertices, sections sorted by number of influences
		rho_at gi 0x72
		local nsec = rho_byte f
		rho_at gi 0x74
		local psec = rho_long f
		local secs = #()
		for s = 0 to (nsec - 1) do (
			rho_at gi (psec + 4 * s)
			local sc = rho_short f
			append secs #(sc, rho_byte f)
		)
		rho_at (rho_find streamKey[1]) 0
		pos = #()
		nrm = #()
		local tw = if cpuTan then 20 else 16
		for s in secs do (
			local one = s[2] == 1
			local words = tw + (if one then 4 else 8)
			for blk = 1 to (s[1] / 4) do (
				local w = for k = 1 to words collect (rho_long f)
				for c = 1 to 4 do (
					local o = 4 * (c - 1)
					append pos (rho_cv [bit.intAsFloat w[o + 1], bit.intAsFloat w[o + 2], bit.intAsFloat w[o + 3]])
					local lastw = w[o + 4]
					if one then (
						append nrm (rho_normal10 lastw)
						append jnt #(w[tw + c] / 48)
						append wgt #(1.0)
					)
					else (
						append nrm (rho_normal10 w[16 + c])
						local ji = w[tw + 4 + c]
						local js = #()
						local ws = #()
						for b = 0 to 3 do (
							local wv = bit.and (bit.shift lastw (-8 * b)) 255
							if wv > 0 do (
								append js (bit.and (bit.shift ji (-8 * b)) 255)
								append ws (wv / 255.0)
							)
						)
						append jnt js
						append wgt ws
					)
				)
			)
		)
		pos.count = nv
		nrm.count = nv
		jnt.count = nv
		wgt.count = nv
	)
	else if isSkin and byteSets.count > 0 do (
		for v = 1 to nv do (
			if byteSets.count == 1 then (
				append jnt #(bit.and byteSets[1][v] 255)
				append wgt #(1.0)
			)
			else (
				local js = #()
				local ws = #()
				for b = 0 to 3 do (
					local wv = bit.and (bit.shift byteSets[1][v] (-8 * b)) 255
					if wv > 0 do (
						append js (bit.and (bit.shift byteSets[2][v] (-8 * b)) 255)
						append ws (wv / 255.0)
					)
				)
				append jnt js
				append wgt ws
			)
		)
	)
	#(pos, tris, nrm, uv1, uv2, cols, jnt, wgt, matKey)
)

-- Writes the game's vertex normals into an Edit Normals modifier as explicit normals.
-- The modifier only answers while it is the one shown in the Modify panel.
fn rho_applyNormals msh faces nrm siz = (
	select msh
	setCommandPanelTaskMode #modify
	local en = edit_normals()
	modPanel.addModToSelection en ui:on
	en.displayLength = siz * 0.03
	modPanel.setCurrentObject en
	getPolygonCount msh		-- evaluates the stack, before that the modifier has no normals
	local cnt = en.getNumNormals()
	if cnt < 1 do (
		completeRedraw()
		cnt = en.getNumNormals()
	)
	if cnt < 1 do throw "Max returned no normals to edit"
	en.makeExplicit selection:#{1..cnt}
	local done = #{}
	local lastId = 0
	local lastV = 0
	for k = 1 to faces.count do (
		local t = faces[k]
		local vs = #(t.x as integer, t.y as integer, t.z as integer)
		for c = 1 to 3 do (
			local id = en.getNormalID k c
			if id > 0 and not done[id] do (
				local n = nrm[vs[c]]
				en.setNormal id &n
				en.setNormalExplicit id explicit:true
				done[id] = true
				lastId = id
				lastV = vs[c]
			)
		)
	)
	-- read one back, so that a failure is reported instead of passing unnoticed
	if lastId > 0 do (
		local got = en.getNormal lastId
		if (distance got nrm[lastV]) > 0.05 do throw "Max did not keep the normals"
	)
	en
)

fn rho_buildMesh objName g boneNodes = (
	local pos = for p in g[1] collect (p * rho_scale)
	local nv = pos.count
	local msh = mesh vertices:pos faces:g[2] name:objName
	local nf = g[2].count
	for k = 1 to nf do setFaceSmoothGroup msh k 1
	meshop.setNumMaps msh 3 keep:true
	if g[4].count == nv do (
		meshop.setMapSupport msh 1 true
		meshop.setNumMapVerts msh 1 nv
		for k = 1 to nv do meshop.setMapVert msh 1 k g[4][k]
		meshop.setNumMapFaces msh 1 nf
		for k = 1 to nf do meshop.setMapFace msh 1 k g[2][k]
	)
	if g[5].count == nv do (
		meshop.setMapSupport msh 2 true
		meshop.setNumMapVerts msh 2 nv
		for k = 1 to nv do meshop.setMapVert msh 2 k g[5][k]
		meshop.setNumMapFaces msh 2 nf
		for k = 1 to nf do meshop.setMapFace msh 2 k g[2][k]
	)
	if rho_optColors and g[6].count == nv do (
		meshop.setMapSupport msh 0 true
		meshop.setNumMapVerts msh 0 nv
		for k = 1 to nv do meshop.setMapVert msh 0 k g[6][k]
		meshop.setNumMapFaces msh 0 nf
		for k = 1 to nf do meshop.setMapFace msh 0 k g[2][k]
	)
	update msh
	-- a problem with one step must not cost the others
	try (msh.material = rho_material g[9])
	catch (append rho_warn (objName + ", material: " + (getCurrentException())))
	if rho_optNormals and g[3].count == nv and nf > 0 do (
		local lo = pos[1]
		local hi = pos[1]
		for p in pos do (
			lo = [amin lo.x p.x, amin lo.y p.y, amin lo.z p.z]
			hi = [amax hi.x p.x, amax hi.y p.y, amax hi.z p.z]
		)
		try (rho_applyNormals msh g[2] g[3] (length (hi - lo)))
		catch (append rho_warn (objName + ", game normals: " + (getCurrentException())))
	)
	if boneNodes.count > 0 do (
		select msh
		setCommandPanelTaskMode #modify
	)
	if boneNodes.count > 0 do (
		local jl = g[7]
		local wl = g[8]
		if jl.count != nv do (
			jl = for v = 1 to nv collect #(0)
			wl = for v = 1 to nv collect #(1.0)
		)
		local used = #{}
		for js in jl do for j in js do used[j + 1] = true
		local skinIds = #()
		local sk = skin()
		addModifier msh sk
		local n = 0
		local last = used.numberSet
		for j in used where j <= boneNodes.count do (
			n += 1
			skinIds[j] = n
			skinOps.addBone sk boneNodes[j] (if n == last then 1 else 0)
		)
		modPanel.setCurrentObject sk
		classOf msh		-- makes Max evaluate the stack, Skin needs that before weights can be set
		redrawViews()
		for v = 1 to nv do (
			local ji = #()
			local ws = #()
			for k = 1 to jl[v].count where skinIds[jl[v][k] + 1] != undefined do (
				append ji skinIds[jl[v][k] + 1]
				append ws wl[v][k]
			)
			if ji.count > 0 do skinOps.replaceVertexWeights sk v ji ws
		)
	)
	msh
)

-- ---------------------------------------------------------------- transforms.  A matrix is an array of 12 floats, row by row.
fn rho_readMatrix f = (for k = 1 to 12 collect (rho_float f))
fn rho_mul a b = (
	local r = #()
	for i = 0 to 2 do for j = 0 to 3 do (
		local v = a[4 * i + 1] * b[j + 1] + a[4 * i + 2] * b[j + 5] + a[4 * i + 3] * b[j + 9]
		if j == 3 do v += a[4 * i + 4]
		append r v
	)
	r
)
fn rho_column m c = [m[c], m[c + 4], m[c + 8]]
-- matrix acting on Z-up data (for mesh nodes)
fn rho_nodeTM m = matrix3 (rho_cv (rho_column m 1)) (-(rho_cv (rho_column m 3))) (rho_cv (rho_column m 2)) ((rho_cv (rho_column m 4)) * rho_scale)
-- orientation of a game-space frame seen in Z-up space (for bones)
fn rho_boneTM m = matrix3 (rho_cv (rho_column m 1)) (rho_cv (rho_column m 2)) (rho_cv (rho_column m 3)) ((rho_cv (rho_column m 4)) * rho_scale)
fn rho_identity = #(1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)
-- one joint in the game (Celine) was saved from uninitialised memory
fn rho_badMatrix m = (
	local bad = (m[1] * m[1] + m[5] * m[5] + m[9] * m[9]) < 0.000001
	for v in m where not (v > -1000000.0 and v < 1000000.0) do bad = true
	bad
)
fn rho_inverseRigid m = (
	-- bind matrices are rotations plus a translation; a few carry an even scale, which is left out
	local s = sqrt (m[1] * m[1] + m[5] * m[5] + m[9] * m[9])
	local r = #(m[1] / s, m[5] / s, m[9] / s, 0.0, m[2] / s, m[6] / s, m[10] / s, 0.0, m[3] / s, m[7] / s, m[11] / s, 0.0)
	for i = 0 to 2 do r[4 * i + 4] = -(r[4 * i + 1] * m[4] + r[4 * i + 2] * m[8] + r[4 * i + 3] * m[12]) / s
	r
)
-- bone names, worked out from the rigs; the game files hold none.  Skeleton key, then the names in joint order.
fn rho_boneNames key = (
	local t = undefined
	case key of (
		"-2128313624_1847475876": t = "Dolly Wheel_01 Wheel_02 Wheel_03 Wheel_04"
		"-2119620814_-1355057090": t = "Base Sign_01 Sign_02 Sign_03"
		"-2077281833_-971584146": t = "Root"
		"-2074677166_1236515214": t = "Base Straw_01 Straw_02 Straw_03"
		"-2047179061_-1210035322": t = "Door Handle"
		"-2045454067_-216986680": t = "Door Handle"
		"-2025921631_213302450": t = "Root"
		"-2020319732_-1381139406": t = "Root"
		"-2010607750_-1341266242": t = "Pillar_01 Pillar_02 Pillar_03 Pillar_04 Pillar_05"
		"-2000632624_1006517484": t = "Root Spine_01 Spine_02 Spine_03 Chest Neck Head Jaw Eye_L Eye_R Clavicle_L UpperArm_L Forearm_L Hand_L Index_01_L Index_02_L Fingers_01_L Fingers_02_L Thumb_01_L Thumb_02_L Clavicle_R UpperArm_R Forearm_R Hand_R Index_01_R Index_02_R Fingers_01_R Fingers_02_R Thumb_01_R Thumb_02_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R"
		"-1998094067_1711500034": t = "Root"
		"-1954111222_-1411438044": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLipCorner_L LowerLip LowerLip_L LowerLip_R LowerLipCorner_R Head Snout Snout_02 Nose Whiskers_L Whiskers_R Eye_L Eye_R EyelidUpperInner_L EyelidLowerInner_L EyelidUpperInner_R EyelidLowerInner_R EyelidUpperOuter_L EyelidLowerOuter_L EyelidUpperOuter_R EyelidLowerOuter_R UpperLipCorner_L Cheek_L BrowOuter_L UpperLip UpperLip_L UpperLip_R UpperLipCorner_R BrowInner_L BrowMiddle_L BrowInner_R BrowMiddle_R BrowOuter_R Cheek_R EarUpper_01_L EarUpper_02_L EarLower_01_L EarLower_02_L EarUpper_01_R EarUpper_02_R EarLower_01_R EarLower_02_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R SpineFlesh Pelvis Thigh_L Shin_L Foot_L Ball_L ToeOuter_L ToeMiddle_L ToeInner_L Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_R Shin_R Foot_R Ball_R ToeOuter_R ToeMiddle_R ToeInner_R HipFleshFront"
		"-1936697709_1949286896": t = "Root"
		"-1934010818_-1907231378": t = "Root"
		"-1908642916_-1241693790": t = "Root"
		"-1907064694_-470593604": t = "ChainTop LinkA_01 LinkA_02 LinkB_01 LinkB_02 Chain_01 LinkC_01 LinkC_02 LinkD_01 LinkD_02 Chain_02 Frame_01 Frame_02 Frame_03"
		"-1892824931_856241498": t = "Root Hips Tail Thigh_L Shin_L Ankle_L Foot_L ToeOuter_01_L ToeOuter_02_L ToeMiddle_01_L ToeMiddle_02_L ToeInner_01_L ToeInner_02_L ToeBack_01_L ToeBack_02_L Thigh_R Shin_R Ankle_R Foot_R ToeOuter_01_R ToeOuter_02_R ToeMiddle_01_R ToeMiddle_02_R ToeInner_01_R ToeInner_02_R ToeBack_01_R ToeBack_02_R Neck_01 Neck_02 Head BeakUpper BeakLower CombFront CombBack Wing_01_L Wing_02_L Wing_01_R Wing_02_R Breast"
		"-1877542170_1499192298": t = "Root"
		"-1874099556_-1892569276": t = "Root RopeBack_01 RopeBack_02 RopeBack_03 RopeBack_04 RopeBack_05 RopeBack_06 RopeBack_07 RopeBack_08 RopeBack_09 RopeBack_10 RopeBack_11 RopeBack_12 RopeBack_13 RopeFront_01 RopeFront_02 RopeFront_03 RopeFront_04 RopeFront_05 RopeFront_06 RopeFront_07 RopeFront_08 RopeFront_09 RopeFront_10 RopeFront_11 RopeFront_12 RopeFront_13 RopeFront_14 RopeFront_15 RopeFront_16"
		"-1872813818_-565856892": t = "Handle Neck Head"
		"-1853831730_-1663350230": t = "Root Spine_01 Spine_02 Spine_03 Spine_04 Chest Neck_01 Neck_02 Jaw Head Ear_01_L Ear_02_L Ear_01_R Ear_02_R Eye_L Eye_R Shoulder_L FrontUpperLeg_L FrontLowerLeg_L FrontPaw_L FrontToes_L FrontToesEnd_L Shoulder_R FrontUpperLeg_R FrontLowerLeg_R FrontPaw_R FrontToes_R FrontToesEnd_R Pelvis Tail_01 Tail_02 Hip_L Thigh_L Shin_L Hock_L HindPaw_L HindPawEnd_L Hip_R Thigh_R Shin_R Hock_R HindPaw_R HindPawEnd_R"
		"-1850274318_1534603316": t = "Bag Neck FlapA_01 FlapA_02 FlapA_03 FlapB_01 FlapB_02 FlapB_03 FlapC_01 FlapC_02 FlapC_03 FlapD_01 FlapD_02 FlapD_03 FlapE_01 FlapE_02 FlapE_03 FlapF_01 FlapF_02 FlapF_03 FlapG_01 FlapG_02 FlapG_03 FlapH_01 FlapH_02 FlapH_03"
		"-1833599922_-965159700": t = "Root"
		"-1828257944_1059186492": t = "Root"
		"-1790384121_-1556613522": t = "Board SnapBarPivot SnapBar Trigger Cheese BarCatch"
		"-1781518004_-216213338": t = "Root Knife_01 Knife_02 Knife_03 Knife_04 Knife_05 Knife_06 Knife_07"
		"-1730896314_-925770952": t = "Body Leg1_01_L Leg1_02_L Leg1_03_L Leg1_04_L Leg2_01_L Leg2_02_L Leg2_03_L Leg2_04_L Leg3_01_L Leg3_02_L Leg3_03_L Leg3_04_L Leg4_01_L Leg4_02_L Leg4_03_L Leg4_04_L ClawArm_01_L ClawArm_02_L Claw_L ClawThumb_L EyeStalk_L Eye_L Leg4_01_R Leg4_02_R Leg4_03_R Leg4_04_R Leg3_01_R Leg3_02_R Leg3_03_R Leg3_04_R Leg2_01_R Leg2_02_R Leg2_03_R Leg2_04_R Leg1_01_R Leg1_02_R Leg1_03_R Leg1_04_R ClawArm_01_R ClawArm_02_R Claw_R ClawThumb_R EyeStalk_R Eye_R Mouth"
		"-1728348066_1848867264": t = "Head Body Tail_01 Tail_02 Tail_03"
		"-1727403316_1420013364": t = "Root"
		"-1723640689_-1358430428": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Head Jaw Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R BrowInner_L BrowMiddle_L BrowOuter_L BrowInner_R BrowMiddle_R BrowOuter_R UpperLip_L Cheek_L UpperLipCorner_L UpperLip_R Cheek_R UpperLipCorner_R Clavicle_L UpperArm_L Forearm_L Hand_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Clavicle_R UpperArm_R Forearm_R Hand_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtSide_01_L SkirtSide_02_L SkirtFront_01 SkirtFront_02 SkirtBack_01_L SkirtBack_02_L SkirtSide_01_R SkirtSide_02_R SkirtBack_01_R SkirtBack_02_R"
		"-1691940148_-301549334": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip_R Head Snout Nose Whiskers_L Whiskers_R Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R Ear_01_L Ear_02_L Ear_01_R Ear_02_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Pinky_01_L Pinky_02_L Index_01_L Index_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Pinky_01_R Pinky_02_R Index_01_R Index_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_L Shin_L Foot_L Ball_L ToeMiddle_L ToeOuter_L ToeInner_L Thigh_R Shin_R Foot_R Ball_R ToeMiddle_R ToeOuter_R ToeInner_R"
		"-1671256856_-819617750": t = "Root"
		"-1655590646_149677972": t = "Root"
		"-1652438355_-1943350506": t = "Root"
		"-1649673814_-796032924": t = "Bucket Handle"
		"-1639488089_-1083036626": t = "Root"
		"-1631922959_2072806216": t = "Root"
		"-1609350134_895362408": t = "Root"
		"-1595925276_-1580641076": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip_R LowerLip LowerLipCorner_L LowerLipCorner_R Head Snout Snout_02 Nose Whiskers_L Whiskers_R Eye_L Eye_R UpperLipCorner_R UpperLip_R UpperLip UpperLip_L UpperLipCorner_L EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R BrowInner_L BrowMiddle_L BrowOuter_L BrowInner_R BrowMiddle_R BrowOuter_R Cheek_L Cheek_R EarLower_01_R EarLower_02_R EarUpper_01_R EarUpper_02_R EarUpper_01_L EarUpper_02_L EarLower_01_L EarLower_02_L Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R ChestFront_L ChestUpperFront_A_L ChestUpperFront_B_L ChestUpperFront_C_L ChestFront_R ChestUpperFront_A_R ChestUpperFront_B_R ChestUpperFront_C_R Pelvis Thigh_L Shin_L Foot_L Ball_L ToeOuter_L ToeMiddle_L ToeInner_L Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_R Shin_R Foot_R Ball_R ToeOuter_R ToeMiddle_R ToeInner_R HipFleshFront_L HipFleshFront_R HipFleshSide_L HipFleshBack_L HipFleshSide_R HipFleshBack_R"
		"-1586598302_-1996585656": t = "Handle Bucket"
		"-1583245876_-2122792912": t = "Root"
		"-1552995373_1837321860": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 HeadBase Jaw Head Eye_L Eye_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R"
		"-1547924360_-1527801952": t = "Plate Switch"
		"-1539525646_-461642134": t = "Root"
		"-1519910170_-1295626464": t = "Root"
		"-1507436633_-1688065648": t = "Body Wing_L Wing_R"
		"-1506252888_-132772166": t = "Root"
		"-1485975284_-488223426": t = "Crate Tomato_01 Tomato_02 Tomato_03 Tomato_04 Tomato_05 Tomato_06 Tomato_07 Tomato_08 Tomato_09 Tomato_10 Tomato_11"
		"-1474903951_-1101982248": t = "Root"
		"-1462594468_-972092324": t = "Root"
		"-1434635784_404399274": t = "Base Platform Tray Fish_01 Fish_02 Fish_03 Fish_04 Fish_05 Fish_06 Fish_07 SupportA_01 SupportA_02 SupportB_01 SupportB_02 SupportC_01 SupportC_02 SupportD_01 SupportD_02 Pointer"
		"-1411572122_1792747168": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip LowerLip_R Head Eye_L Eye_R EyelidUpper_L EyelidUpper_R BrowInner_L BrowOuter_L UpperLip BrowInner_R BrowOuter_R EyelidLower_L EyelidLower_R UpperLip_L UpperLip_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtSide_01_L SkirtSide_02_L SkirtBack_01_L SkirtBack_02_L SkirtFront_01 SkirtFront_02 SkirtSide_01_R SkirtSide_02_R SkirtBack_01_R SkirtBack_02_R"
		"-1385543872_-316845306": t = "Stove Flame_01 Flame_02"
		"-1342204985_-1501992418": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip_R LowerLip LowerLipCorner_L LowerLipCorner_R Head Snout Snout_02 Nose Whiskers_L Whiskers_R Eye_L Eye_R UpperLipCorner_R UpperLip_R UpperLip UpperLip_L UpperLipCorner_L EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R BrowInner_L BrowMiddle_L BrowOuter_L BrowInner_R BrowMiddle_R BrowOuter_R Cheek_L Cheek_R EarLower_01_R EarLower_02_R EarUpper_01_R EarUpper_02_R EarUpper_01_L EarUpper_02_L EarLower_01_L EarLower_02_L Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R ChestFront_L ChestUpperFront_A_L ChestUpperFront_B_L ChestUpperFront_C_L ChestFront_R ChestUpperFront_A_R ChestUpperFront_B_R ChestUpperFront_C_R Pelvis Thigh_L Shin_L Foot_L Ball_L ToeOuter_L ToeMiddle_L ToeInner_L Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_R Shin_R Foot_R Ball_R ToeOuter_R ToeMiddle_R ToeInner_R HipFleshFront_L HipFleshFront_R HipFleshSide_L HipFleshBack_L HipFleshSide_R HipFleshBack_R"
		"-1307632589_-1339314070": t = "Root"
		"-1306979739_471321700": t = "Root"
		"-1303721924_1626100650": t = "Frame RearWheel Handlebar Basket_01 Basket_02 Crank PedalArm_L Pedal_L PedalArm_R Pedal_R Fork FrontWheel"
		"-1300356725_1609851854": t = "Root Belly Spine Chest LowerJaw Chin Tongue_01 Tongue_02 Tongue_03 Head Eye_L Eye_R UpperArm_L Forearm_L Wrist_L Hand_L FingerBack_01_L FingerBack_02_L FingerBack_03_L FingerMiddle_01_L FingerMiddle_02_L FingerMiddle_03_L FingerFront_01_L FingerFront_02_L FingerFront_03_L Thumb_01_L Thumb_02_L Thumb_03_L UpperArm_R Forearm_R Wrist_R Hand_R FingerBack_01_R FingerBack_02_R FingerBack_03_R FingerMiddle_01_R FingerMiddle_02_R FingerMiddle_03_R FingerFront_01_R FingerFront_02_R FingerFront_03_R Thumb_01_R Thumb_02_R Thumb_03_R Hips Thigh_L Thigh_R"
		"-1298522781_-1798576156": t = "Hinge ShellBack ShellFront"
		"-1260340000_-619938446": t = "Body ClawArm_01_L ClawArm_02_L Claw_L ClawThumb_L ClawArm_01_R ClawArm_02_R Claw_R ClawThumb_R"
		"-1243497204_342977040": t = "MopHead Handle"
		"-1241540396_-1670786568": t = "Cart WheelBack_R WheelBack_L WheelFront_L WheelFront_R"
		"-1230401195_1371912568": t = "Root Spine_01 Spine_02 Spine_03 Chest Neck Head Jaw Eye_R Eye_L Clavicle_L UpperArm_L Forearm_L Hand_L Index_01_L Index_02_L Fingers_01_L Fingers_02_L Thumb_01_L Thumb_02_L Clavicle_R UpperArm_R Forearm_R Hand_R Index_01_R Index_02_R Fingers_01_R Fingers_02_R Thumb_01_R Thumb_02_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R"
		"-1217070446_1792288338": t = "Root"
		"-1206053607_568283240": t = "Root Door_L Door_R"
		"-1204182121_690139102": t = "Barrel Sail"
		"-1202151185_-1289458726": t = "Root"
		"-1198529905_-1782671458": t = "Root"
		"-1138660103_-1188346670": t = "Burner Flame1_01 Flame1_02 Flame2_01 Flame2_02 Flame3_01 Flame3_02 Flame4_01 Flame4_02 Flame5_01 Flame5_02"
		"-1132553989_-1459719240": t = "Root"
		"-1127900053_1892364796": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Head Jaw LowerLip_L LowerLip_R Snout Nose Whiskers_L Whiskers_R Ear_01_L Ear_02_L Eye_R Eye_L Ear_01_R Ear_02_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R Brow_R Brow_L Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Ball_L ToeMiddle_L ToeOuter_L ToeInner_L Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_R Shin_R Foot_R Ball_R ToeMiddle_R ToeOuter_R ToeInner_R HipFleshFront_L HipFleshBack_L HipFleshBack_R HipFleshFront_R"
		"-1108137986_752959218": t = "Root"
		"-1102793793_-1408682618": t = "Root"
		"-1069176734_-892727054": t = "Box Cake Flap FlapEnd"
		"-1065416286_1283191110": t = "Gun Pump Barrel"
		"-1055971732_474169362": t = "Body Head FinUpper FinLower Jaw Tail_01 Tail_02"
		"-1054010758_942894442": t = "Jar Lid"
		"-1011817711_453792782": t = "Root Door_01 Door_02 DoorHandle_02 Door_03 DoorHandle_03"
		"-1004437024_1219131748": t = "Rope_01 Rope_02 Rope_03 Rope_04 Rope_05 Rope_06 Rope_07 Rope_08 Rope_09 Rope_10 Rope_11 Rope_12 Rope_13 Rope_14 Rope_15 Rope_16 Rope_17 Rope_18 Rope_19 Rope_20 Rope_21 Rope_22 Rope_23 Rope_24 Rope_25 Rope_26 Rope_27 Rope_28 Rope_29 Rope_30 Rope_31 Rope_32 Rope_33 Rope_34 Rope_35 Rope_36 Rope_37 Rope_38 Rope_39 Rope_40 Rope_41 Rope_42 Rope_43 Rope_44 Rope_45 Rope_46 Rope_47 Rope_48 Rope_49 Rope_50 Rope_51"
		"-999854796_-1946479646": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip LowerLip_L LowerLipCorner_L LowerLip_R LowerLipCorner_R Head Snout Snout_02 Nose Eye_L Eye_R UpperLip UpperLip_L UpperLipCorner_L UpperLip_R UpperLipCorner_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R Cheek_L BrowInner_L BrowOuter_L BrowMiddle_L BrowInner_R BrowOuter_R Cheek_R BrowMiddle_R EarLower_01_L EarLower_02_L EarUpper_01_L EarUpper_02_L EarUpper_01_R EarUpper_02_R EarLower_01_R EarLower_02_R CollarBack Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R SpineFlesh Pelvis Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_L Shin_L Foot_L Ball_L ToeMiddle_L ToeOuter_L ToeInner_L ShinFlesh_L ThighFlesh_L Thigh_R Shin_R Foot_R Ball_R ToeMiddle_R ToeOuter_R ToeInner_R ShinFlesh_R ThighFlesh_R"
		"-997492920_1367449982": t = "Root"
		"-997104123_2143621324": t = "Root"
		"-970714088_95598046": t = "Root"
		"-911323528_-1303215512": t = "Hips Chest Head Jaw UpperArm_L Forearm_L Hand_L Fingers_L Thumb_L UpperArm_R Forearm_R Hand_R Fingers_R Thumb_R"
		"-910347520_378830458": t = "Body Neck Head Tail Wing_01_L Wing_02_L Wing_01_R Wing_02_R Thigh_L Shin_L Foot_L Thigh_R Shin_R Foot_R"
		"-894426287_-281968944": t = "Root"
		"-855138325_2085033832": t = "Head Body Tail_01 Tail_02"
		"-824379428_-439311764": t = "Pot TentacleLower_01_L TentacleLower_02_L TentacleLower_03_L TentacleLower_04_L TentacleLower_05_L TentacleLower_06_L TentacleLower_07_L TentacleLower_08_L Head Mantle_01 Mantle_02 Eye_L Eye_R Eyelid_L Eyelid_R TentacleUpper_01_L TentacleUpper_02_L TentacleUpper_03_L TentacleUpper_04_L TentacleUpper_05_L TentacleUpper_06_L TentacleUpper_07_L TentacleUpper_08_L TentacleUpper_01_R TentacleUpper_02_R TentacleUpper_03_R TentacleUpper_04_R TentacleUpper_05_R TentacleUpper_06_R TentacleUpper_07_R TentacleUpper_08_R TentacleLower_01_R TentacleLower_02_R TentacleLower_03_R TentacleLower_04_R TentacleLower_05_R TentacleLower_06_R TentacleLower_07_R TentacleLower_08_R"
		"-820092946_-518387450": t = "Body Tail_01 Tail_02 ClawArm_01_L ClawArm_02_L Claw_L ClawThumb_L ClawArm_01_R ClawArm_02_R Claw_R ClawThumb_R Leg4_01_L Leg4_02_L Leg4_03_L Leg3_01_L Leg3_02_L Leg3_03_L Leg2_01_L Leg2_02_L Leg2_03_L Leg1_01_L Leg1_02_L Leg1_03_L Antenna_01_L Antenna_02_L Antenna_03_L Leg1_01_R Leg1_02_R Leg1_03_R Leg2_01_R Leg2_02_R Leg2_03_R Leg3_01_R Leg3_02_R Leg3_03_R Leg4_01_R Leg4_02_R Leg4_03_R Antenna_01_R Antenna_02_R Antenna_03_R Eye_L Eye_R"
		"-817578934_26514496": t = "Frame RearWheel Handlebar Basket_01 Basket_02 Crank PedalArm_L Pedal_L PedalArm_R Pedal_R Fork FrontWheel"
		"-816991158_1285429720": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Head Jaw LowerLip_L LowerLip_R Snout Nose Ear_01_L Ear_02_L Ear_01_R Ear_02_R Eye_R Eye_L EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R Brow_L Brow_R Whiskers_L Whiskers_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Ball_L ToeMiddle_L ToeOuter_L ToeInner_L Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_R Shin_R Foot_R Ball_R ToeMiddle_R ToeOuter_R ToeInner_R HipFleshFront_L HipFleshBack_L HipFleshFront_R HipFleshBack_R"
		"-811947539_1361587050": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip LowerLip_R Head Nose Eye_L Hair Eye_R EyelidUpper_L EyelidUpper_R UpperLip EyelidLower_L EyelidLower_R Cheek_L CheekInner_L BrowOuter_L BrowInner_L CheekInner_R Cheek_R BrowOuter_R BrowInner_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtFront_01 SkirtFront_02 SkirtBack_01_L SkirtBack_02_L SkirtFront_01_L SkirtFront_02_L SkirtBack_01_R SkirtBack_02_R SkirtFront_01_R SkirtFront_02_R"
		"-780892356_-2038812022": t = "Hips Chest Neck Head Jaw UpperArm_L Forearm_L Hand_L Fingers_L Thumb_L UpperArm_R Forearm_R Hand_R Fingers_R Thumb_R"
		"-770456929_1289472156": t = "Root"
		"-764112512_-262869548": t = "Root"
		"-757109001_-1113828198": t = "Root"
		"-721844050_1632996856": t = "Base Card_01 Card_02"
		"-719387386_1661104098": t = "Root Body Barrel"
		"-717087384_-2109405326": t = "Root Base Paddle_01 Paddle_02 Paddle_03 Paddle_04"
		"-715884943_682924546": t = "Root"
		"-712349363_-1779895676": t = "Yolk_01 Trail_01 Trail_02 Trail_03 Trail_04"
		"-688848017_1589120184": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip_R Head Nose Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R BrowInner_L BrowOuter_L BrowInner_R UpperLip_L UpperLip_R BrowOuter_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R ChestUpperFront_R ChestUpperFront_R_02 Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R"
		"-688411670_1812386868": t = "Body Tail"
		"-676441961_1766180214": t = "Root"
		"-675502252_-260753880": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip_R Head Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R BrowOuter_L BrowInner_L Hat_01 Hat_02 BrowInner_R BrowOuter_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R SpineFlesh Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtSide_01_L SkirtSide_02_L SkirtFront_01_L SkirtFront_02_L SkirtFront_01_R SkirtFront_02_R SkirtSide_01_R SkirtSide_02_R"
		"-675402614_155386490": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip_R Head Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R Brow_L Brow_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtFront_01 SkirtFront_02 SkirtSide_01_L SkirtSide_02_L SkirtSide_01_R SkirtSide_02_R"
		"-658544090_1385429872": t = "Root"
		"-637508445_421745390": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw Head Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R Hair Brow_L Brow_R Clavicle_L UpperArm_L Forearm_L Hand_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtFront_L SkirtFront_R"
		"-634256346_147035904": t = "Root Hips Spine_01 Spine_02 Chest Neck Head Ears Jaw Mouth Nose FrontUpperLeg_L FrontLowerLeg_L FrontPaw_L FrontUpperLeg_R FrontLowerLeg_R FrontPaw_R Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_L Shin_L Hock_L HindPaw_L Thigh_R Shin_R Hock_R HindPaw_R Flank_R Flank_L"
		"-630117583_1411755752": t = "Root Door_L DoorKnob_L Door_R"
		"-565566129_-1399171634": t = "Body Abdomen Legs_L Legs_R"
		"-559762895_1377023700": t = "Root"
		"-557581803_1193847420": t = "Root"
		"-531013858_885584484": t = "Head Body Tail_01 Tail_02 Tail_03"
		"-508143505_-1557445220": t = "Root"
		"-483202867_-474828592": t = "Root"
		"-471194562_1743697590": t = "Door Handle_01 Handle_02"
		"-468807653_-886548232": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw Head Snout Snout_02 Nose WhiskerBase Whiskers_L Whiskers_R EarUpper_01_L EarUpper_02_L EarLower_01_L EarLower_02_L Eye_L EyelidUpper_L EyelidLower_L Eye_R EyelidUpper_R EyelidLower_R EarLower_01_R EarLower_02_R EarUpper_01_R EarUpper_02_R HairTuft_01 HairTuft_02 CollarSide_L CollarSide_R Clavicle_L UpperArm_L Forearm_L Hand_L Index_01_L Index_02_L Middle_01_L Middle_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Index_01_R Index_02_R Middle_01_R Middle_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R SpineFlesh Pelvis Thigh_L Shin_L Foot_L Ball_L ToeOuter_L ToeMiddle_L ToeInner_L Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_R Shin_R Foot_R Ball_R ToeOuter_R ToeMiddle_R ToeInner_R HipFleshFront_L HipFleshBack_L HipFleshFront_R HipFleshBack_R"
		"-460764350_794280710": t = "Base Top"
		"-456655405_-1102756694": t = "Root"
		"-455590721_-2121839896": t = "Root"
		"-445338023_-863034454": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip LowerLip_L LowerLip_R Head EarLower_01_L EarLower_02_L Snout Snout_02 Nose Whiskers_L Whiskers_R Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R EarUpper_01_L EarUpper_02_L EarLower_01_R EarLower_02_R EarUpper_01_R EarUpper_02_R BrowInner_L BrowOuter_L BrowInner_R BrowOuter_R UpperLip Cheek_L Cheek_R CollarBack CollarSide_L CollarSide_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R SpineFlesh Pelvis Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_L Shin_L Foot_L Ball_L ToeOuter_L ToeMiddle_L ToeInner_L Thigh_R Shin_R Foot_R Ball_R ToeOuter_R ToeMiddle_R ToeInner_R HipFleshFront_L HipFleshSide_L HipFleshBack_L HipFleshFront_R HipFleshSide_R HipFleshBack_R"
		"-383898732_-1385467000": t = "Root"
		"-376933035_-708484680": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip LowerLip_L LowerLip_R Head Eye_L Eye_R EyelidUpper_L EyelidLower_R EyelidLower_L EyelidUpper_R BrowInner_L BrowOuter_L Cheek_L UpperLip BrowInner_R BrowOuter_R Cheek_R UpperLip_L UpperLip_R Hat_01 Hat_02 CollarFront_L CollarFront CollarFront_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtFront_01 SkirtFront_02 SkirtFront_01_L SkirtFront_02_L SkirtBack_01_L SkirtBack_02_L SkirtFront_01_R SkirtFront_02_R SkirtBack_01_R SkirtBack_02_R"
		"-375821769_1212565056": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip LowerLip_R Head Nose Eye_L Hair Eye_R EyelidUpper_L EyelidUpper_R UpperLip EyelidLower_L EyelidLower_R Cheek_L CheekInner_L BrowOuter_L BrowInner_L CheekInner_R Cheek_R BrowOuter_R BrowInner_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtFront_01 SkirtFront_02 SkirtBack_01_L SkirtBack_02_L SkirtFront_01_L SkirtFront_02_L SkirtBack_01_R SkirtBack_02_R SkirtFront_01_R SkirtFront_02_R"
		"-346401715_-862304386": t = "Root ShellBottom ShellTop"
		"-332744672_1928056010": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Head Jaw LowerLip_L LowerLip_R Snout Nose Whiskers_L Whiskers_R Ear_01_L Ear_02_L Ear_01_R Ear_02_R Eye_L Eye_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_L Shin_L Foot_L Ball_L ToeMiddle_L ToeOuter_L ToeInner_L Thigh_R Shin_R Foot_R Ball_R ToeMiddle_R ToeOuter_R ToeInner_R"
		"-323084769_-1298902534": t = "Root"
		"-317020106_95096770": t = "Root Spine_01 Spine_02 Spine_03 Chest Neck HeadBase Jaw Head Eye_L Eye_R Ear_L Ear_R Throat Shoulder_L FrontUpperLeg_L FrontLowerLeg_L FrontPaw_L FrontToes_L Shoulder_R FrontUpperLeg_R FrontLowerLeg_R FrontPaw_R FrontToes_R Withers Breast Pelvis Tail_01 Tail_02 Tail_03 Tail_04 Tail_05 Tail_06 Tail_07 Thigh_L Shin_L Hock_L HindPaw_L HindToes_L Thigh_R Shin_R Hock_R HindPaw_R HindToes_R Rump"
		"-297723743_-1083807266": t = "Handle Canopy"
		"-290225283_1154318072": t = "Root"
		"-286381136_485414664": t = "Root"
		"-281917174_-2094951260": t = "Body Stem Tip"
		"-281046105_93951658": t = "Root"
		"-270766203_-1858544394": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw Head Eye_L Eye_R Eyelid_L Eyelid_R Brow_R Brow_L Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Sleeve_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Sleeve_R Pelvis Thigh_L Shin_L Foot_L Toe_L ThighClothA_01_L ThighClothA_02_L ThighClothC_01_L ThighClothC_02_L ThighClothB_01_L ThighClothB_02_L SkirtFront_01 SkirtFront_02 SkirtBack_01 SkirtBack_02 SkirtFront_A SkirtFront_B SkirtFront_C Thigh_R Shin_R Foot_R Toe_R ThighClothA_01_R ThighClothA_02_R ThighClothC_01_R ThighClothC_02_R ThighClothB_01_R ThighClothB_02_R"
		"-262187032_37787802": t = "Root"
		"-241662143_29901142": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Head Jaw Eye_L Eye_R EyelidUpper_L EyelidUpper_R EyelidLower_R EyelidLower_L Hat BrowOuter_L BrowInner_L BrowInner_R BrowOuter_R Clavicle_L UpperArm_L Forearm_L Hand_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Clavicle_R UpperArm_R Forearm_R Hand_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtFront_01 SkirtFront_02 SkirtSide_01_L SkirtSide_02_L SkirtBack_01_L SkirtBack_02_L SkirtSide_01_R SkirtSide_02_R SkirtBack_01_R SkirtBack_02_R"
		"-237406956_-958045386": t = "Body_01 Body_02 Head FinFront FinBack Tail"
		"-233845599_2122377644": t = "Root Fish_01 Fish_02 Fish_03 Fish_04 Fish_05 Fish_06 Fish_07 Fish_08 Fish_09 Fish_10 Fish_11"
		"-226367396_-1922060004": t = "Root"
		"-199631973_1705792018": t = "Spine Cover_L Pages_L PageEdge_L PageCornerTop_L PageCornerBottom_L Cover_R Pages_R PageEdge_R PageCornerTop_R PageCornerBottom_R"
		"-166800592_-1357215718": t = "Bag Neck FlapA_01 FlapA_02 FlapA_03 FlapB_01 FlapB_02 FlapB_03 FlapC_01 FlapC_02 FlapC_03 FlapD_01 FlapD_02 FlapD_03 FlapE_01 FlapE_02 FlapE_03 FlapF_01 FlapF_02 FlapF_03 FlapG_01 FlapG_02 FlapG_03 FlapH_01 FlapH_02 FlapH_03"
		"-164291593_1878687082": t = "Head Body Tail_01 Tail_02"
		"-131612892_-201612820": t = "Jar Lid"
		"-114330531_-1797808524": t = "Root"
		"-83879700_-800642654": t = "HairBase HairFrontA_01 HairFrontA_02 HairFrontA_03 HairFrontB_01 HairFrontB_02 HairFrontB_03 HairSideA_01_L HairSideA_02_L HairSideA_03_L HairSideB_01_L HairSideB_02_L HairSideB_03_L Remy_Root Remy_Spine_01 Remy_Spine_02 Remy_Chest Remy_Neck_01 Remy_Neck_02 Remy_Head Remy_Jaw Remy_Snout Remy_Nose Remy_Whiskers_L Remy_Whiskers_R Remy_Ear_L Remy_Ear_R Remy_Clavicle_L Remy_UpperArm_L Remy_Forearm_L Remy_Hand_L Remy_Fingers_01_L Remy_Fingers_02_L Remy_Clavicle_R Remy_UpperArm_R Remy_Forearm_R Remy_Hand_R Remy_Fingers_01_R Remy_Fingers_02_R Remy_Pelvis Remy_Thigh_L Remy_Shin_L Remy_Foot_L Remy_Toe_L Remy_Tail_01 Remy_Tail_02 Remy_Tail_03 Remy_Tail_04 Remy_Thigh_R Remy_Shin_R Remy_Foot_R Remy_Toe_R Hat_01 Hat_02 Hat_03"
		"-61363686_278478128": t = "Root"
		"-59606577_-1656459000": t = "Root Spine_01 Spine_02 Chest Neck_01 Neck_02 Neck_03 Jaw LowerLip_L LowerLip_R Chin LowerLip Head Eye_L Eye_R Hat_01 Hat_02 Cheek_L BrowInner_L BrowInner_R Cheek_R EyelidUpper_L EyelidLower_L EyelidUpper_R EyelidLower_R BrowMiddle_R BrowOuter_R BrowOuter_L BrowMiddle_L CollarFront_L CollarFront_R Clavicle_L UpperArm_L Forearm_L Hand_L Middle_01_L Middle_02_L Index_01_L Index_02_L Pinky_01_L Pinky_02_L Thumb_01_L Thumb_02_L Thumb_03_L Clavicle_R UpperArm_R Forearm_R Hand_R Middle_01_R Middle_02_R Index_01_R Index_02_R Pinky_01_R Pinky_02_R Thumb_01_R Thumb_02_R Thumb_03_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R SkirtFront_L SkirtFront SkirtSide_L SkirtSide_R SkirtFront_R SkirtBack_L SkirtBack SkirtBack_R"
		"-55177040_1150659968": t = "Body Tail_01 Tail_02 Head Mouth GillFin LowerFin"
		"-52541159_1411742768": t = "Root Spine_01 Spine_02 Spine_03 Chest Neck Head Jaw Eye_R Eye_L Clavicle_L UpperArm_L Forearm_L Hand_L Index_01_L Index_02_L Fingers_01_L Fingers_02_L Thumb_01_L Thumb_02_L Clavicle_R UpperArm_R Forearm_R Hand_R Index_01_R Index_02_R Fingers_01_R Fingers_02_R Thumb_01_R Thumb_02_R Pelvis Thigh_L Shin_L Foot_L Toe_L Thigh_R Shin_R Foot_R Toe_R"
	)
	if t == undefined then #() else filterString t " "
)

-- returns #(parents, bind matrices, scale of each stored inverse matrix, clips have a root motion track)
fn rho_readSkeleton si = (
	local f = rho_file
	rho_at si 4
	local cnt = rho_short f
	rho_at si 1
	local fullHeader = (rho_byte f) != 0
	rho_at si (if fullHeader then 0x10 else 0x0C)
	local par = rho_long f
	rho_at si 0x18
	local mats = rho_long f
	rho_at si par
	local parents = for k = 1 to cnt collect (rho_byte f)
	rho_at si mats
	local raw = for k = 1 to cnt collect (rho_readMatrix f)
	local tms = for k = 1 to cnt collect (if rho_badMatrix raw[k] then undefined else rho_boneTM (rho_inverseRigid raw[k]))
	for k = 1 to cnt where tms[k] == undefined do (
		local sum = [0.0, 0.0, 0.0]
		local kids = 0
		for c = k + 1 to cnt where parents[c] == k - 1 and tms[c] != undefined do (
			sum += tms[c].row4
			kids += 1
		)
		tms[k] = matrix3 [1, 0, 0] [0, 0, 1] [0, -1, 0] (if kids > 0 then sum / kids else sum)
	)
	local scales = for m in raw collect (if rho_badMatrix m then 1.0 else sqrt (m[1] * m[1] + m[5] * m[5] + m[9] * m[9]))
	#(parents, tms, scales, fullHeader)
)

fn rho_skeleton rig rigKey modelName = (
	local parents = rig[1]
	local tms = rig[2]
	local cnt = parents.count
	local names = rho_boneNames rigKey
	local bones = #()
	local lo = [1e9, 1e9, 1e9]
	local hi = [-1e9, -1e9, -1e9]
	for t in tms do (
		lo = [amin lo.x t.row4.x, amin lo.y t.row4.y, amin lo.z t.row4.z]
		hi = [amax hi.x t.row4.x, amax hi.y t.row4.y, amax hi.z t.row4.z]
	)
	local siz = amax (length (hi - lo)) 0.001
	for k = 1 to cnt do (
		local len = siz * 0.03
		local first = true
		for c = 1 to cnt where c != k and parents[c] == k - 1 do (
			local d = distance tms[k].row4 tms[c].row4
			if d > siz * 0.002 and (first or d < len) do (
				len = d
				first = false
			)
		)
		local bn = boneSys.createBone [0,0,0] [len,0,0] [0,0,1]
		bn.name = if names.count == cnt then names[k] else modelName + "_Bone_" + (formattedPrint (k - 1) format:"03d")
		bn.width = siz * 0.008
		bn.height = siz * 0.008
		bn.transform = tms[k]
		bn.wireColor = color 255 255 0
		bn.renderable = false
		bn.setBoneEnable false 0
		append bones bn
	)
	for k = 1 to cnt where parents[k] < k - 1 do bones[k].parent = bones[parents[k] + 1]
	-- yellow wire skeleton: only the links between the joints are drawn.  A lone bone has no link, so it gets a wire box.
	for b in bones do (
		if cnt > 1 then (
			b.showLinks = true
			b.showLinksOnly = true
		)
		else b.boxMode = true
	)
	bones
)

-- list of #(geometry index, matrix) for a model, following nested models
fn rho_parts mi depth = (
	local f = rho_file
	rho_at mi 0
	local geoms = rho_short f
	local rends = rho_short f
	local nodes = rho_short f
	local refs = rho_short f
	rho_at mi 0x0A
	local pts = rho_byte f
	local spots = rho_byte f
	rho_at mi 0x20
	local tmLocal = for k = 1 to nodes collect (rho_readMatrix f)
	rho_at mi (0x20 + 48 * nodes + 16 * pts + 32 * spots)
	local gkeys = for k = 1 to geoms collect (rho_key f)
	local rkeys = for k = 1 to refs collect (rho_key f)
	local rgeom = for k = 1 to rends collect (rho_short f)
	local parents = for k = 1 to nodes collect (rho_short f)
	local rnode = for k = 1 to rends collect (rho_short f)
	local refnode = for k = 1 to refs collect (rho_short f)
	local wtm = #(rho_identity())
	for k = 1 to nodes do append wtm (rho_mul wtm[parents[k] + 1] tmLocal[k])
	local result = #()
	for k = 1 to rends do (
		local gi = rho_find gkeys[rgeom[k] + 1]
		if gi != 0 do append result #(gi, wtm[rnode[k] + 1])
	)
	if depth < 4 do for k = 1 to refs do (
		local ri = rho_find rkeys[k]
		if ri != 0 do for p in (rho_parts ri (depth + 1)) do append result #(p[1], rho_mul wtm[refnode[k] + 1] p[2])
	)
	result
)

fn rho_importModel mi = (
	local f = rho_file
	local modelName = rho_name mi
	rho_at mi 0x10
	local si = rho_find (rho_key f)
	local boneNodes = #()
	if rho_optSkin and si != 0 do (
		local rig = rho_readSkeleton si
		boneNodes = rho_skeleton rig rho_aKey[si] modelName
		if rho_rigs == undefined do rho_rigs = #()
		append rho_rigs #(rho_aKey[mi], boneNodes, rig, rho_scale)
	)
	local made = #()
	local cacheIdx = #()
	local cacheObj = #()
	local n = 0
	for p in (rho_parts mi 0) do (
		local objName = modelName + "_" + (formattedPrint n format:"03d")
		n += 1
		local c = findItem cacheIdx p[1]
		local obj = undefined
		if c != 0 and boneNodes.count == 0 then (
			obj = instance cacheObj[c]
			obj.name = objName
		)
		else (
			obj = rho_buildMesh objName (rho_geometry p[1]) boneNodes
			append cacheIdx p[1]
			append cacheObj obj
		)
		if boneNodes.count == 0 do obj.transform = rho_nodeTM p[2]
		append made obj
	)
	made
)

-- ---------------------------------------------------------------- animations
-- 32-bit references: the top 8 bits are the upper half of the id, the other 24 the lower
fn rho_shortKey v = ((bit.and (bit.shift v (-24)) 255) as string) + "_" + ((bit.and v 0xFFFFFF) as string)

-- reads one value: a point for positions and scales, x y z w for rotations
fn rho_value f comps = (
	local x = rho_float f
	local y = rho_float f
	local z = rho_float f
	if comps == 4 then #(x, y, z, rho_float f) else [x, y, z]
)
-- one of the three track groups (0 position, 1 rotation, 2 scale) as #(frames per track, values per track)
fn rho_clipPart i part firstOnly = (
	local f = rho_file
	rho_at i 8
	local rec = (rho_long f) + 40 * part
	rho_at i (rec + 4)
	local comps = rho_byte f
	local bytes = rho_byte f
	local cnt = rho_byte f
	local nd = rho_byte f
	local nc = rho_byte f
	rho_at i (rec + 0x14)
	local pDef = rho_long f
	local pCon = rho_long f
	local pList = rho_long f
	local blocks = rho_long f
	local pBlk = rho_long f
	if comps != (if part == 1 then 4 else 3) or bytes != comps * 4 or nd + nc > cnt do throw "This animation is damaged."
	rho_at i pList
	local order = for k = 1 to cnt collect ((rho_byte f) + 1)
	local frames = for k = 1 to cnt collect #(0)
	local vals = for k = 1 to cnt collect #()
	rho_at i pDef
	local def = rho_value f comps
	for k = 1 to nd do vals[order[k]] = #(def)
	rho_at i pCon
	for k = nd + 1 to nd + nc do vals[order[k]] = #(rho_value f comps)
	local next = nd + nc
	for b = 0 to (blocks - 1) do (
		rho_at i (pBlk + 16 * b)
		local o = rho_long f
		local keys = rho_long f
		local stride = rho_short f
		local joints = rho_short f
		if next + joints > cnt or stride < 4 + joints * bytes do throw "This animation is damaged."
		for k = 1 to joints do (
			frames[order[next + k]] = #()
			vals[order[next + k]] = #()
		)
		if firstOnly do keys = 1
		for q = 0 to (keys - 1) do (
			rho_at i (o + q * stride)
			local fr = rho_long f
			for k = 1 to joints do (
				append frames[order[next + k]] fr
				append vals[order[next + k]] (rho_value f comps)
			)
		)
		next += joints
	)
	#(frames, vals)
)
fn rho_clipTracks i = (
	rho_at i 8
	local at0 = rho_long rho_file
	rho_at i (at0 + 6)
	rho_byte rho_file
)
fn rho_sample trackFrames trackVals fr = (
	local n = trackFrames.count
	if n == 1 or fr <= trackFrames[1] then trackVals[1]
	else if fr >= trackFrames[n] then trackVals[n]
	else (
		local k = 1
		while trackFrames[k + 1] <= fr do k += 1
		local t = (fr - trackFrames[k]) as float / (trackFrames[k + 1] - trackFrames[k])
		local a = trackVals[k]
		local b = trackVals[k + 1]
		if t == 0.0 then a
		else if classOf a == Array then (
			local d = a[1] * b[1] + a[2] * b[2] + a[3] * b[3] + a[4] * b[4]
			local s = if d < 0.0 then -1.0 else 1.0
			for c = 1 to 4 collect (a[c] + (s * b[c] - a[c]) * t)
		)
		else a + (b - a) * t
	)
)
-- rotation as a matrix whose rows are the turned axes
fn rho_quatTM q = (
	local l = sqrt (q[1] * q[1] + q[2] * q[2] + q[3] * q[3] + q[4] * q[4])
	if l < 0.000001 then matrix3 [1, 0, 0] [0, 1, 0] [0, 0, 1] [0, 0, 0]
	else (
		local x = q[1] / l
		local y = q[2] / l
		local z = q[3] / l
		local w = q[4] / l
		matrix3 [1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + z * w), 2.0 * (x * z - y * w)] [2.0 * (x * y - z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + x * w)] [2.0 * (x * z + y * w), 2.0 * (y * z - x * w), 1.0 - 2.0 * (x * x + y * y)] [0, 0, 0]
	)
)

fn rho_plain s = (
	local r = toLower s
	for e in #("_geo", "_rig", "_bound", "_bnd", "_rig") do (
		if r.count > e.count and (substring r (r.count - e.count + 1) e.count) == e do r = substring r 1 (r.count - e.count)
	)
	r
)
-- split at separators, digits and capitals
fn rho_words s = (
	local up = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
	local dn = "abcdefghijklmnopqrstuvwxyz"
	local w = #("")
	local wasLow = false
	for k = 1 to s.count do (
		local c = s[k]
		local isUp = false
		local isLow = false
		for q = 1 to 26 do (
			if (bit.charAsInt c) == (bit.charAsInt up[q]) do isUp = true
			if (bit.charAsInt c) == (bit.charAsInt dn[q]) do isLow = true
		)
		if (not isUp and not isLow) or (isUp and wasLow) do append w ""
		if isUp or isLow do w[w.count] = w[w.count] + (toLower c)
		wasLow = isLow
	)
	w
)
-- asset indices of the animations that belong to a model: those the game links to it first, then those that fit its skeleton
fn rho_clipsFor mi = (
	local f = rho_file
	rho_at mi 0x10
	local si = rho_find (rho_key f)
	local linked = #()
	local fitting = #()
	if si != 0 do (
		local rig = rho_readSkeleton si
		local parents = rig[1]
		local n = parents.count
		local first = if rig[4] then 1 else 0
		local links = #{}
		for i = 1 to rho_aType.count where rho_aType[i] == 160305452 and rho_aSize[i] >= 52 do (
			rho_at i 0
			if (rho_key f) == rho_aKey[mi] do (
				rho_at i 48
				local st = rho_find (rho_shortKey (rho_long f))
				if st != 0 and rho_aType[st] == 1636349426 do (
					rho_at st 0
					local vals = for k = 1 to rho_aSize[st] / 4 collect (rho_long f)
					for v in vals do (
						local c = rho_find (rho_shortKey v)
						if c != 0 and rho_aType[c] == -1693131404 do links[c] = true
					)
				)
			)
		)
		local size = 0.001
		local offs = for k = 1 to n collect (
			if parents[k] < k - 1 then (
				local o = (rig[2][k] * (inverse rig[2][parents[k] + 1])).row4 / rho_scale
				size = amax size (abs o.x) (abs o.y) (abs o.z)
				o
			)
			else undefined
		)
		local own = rho_plain (rho_name mi)
		local head = (filterString own "_")[1]
		local rigNames = #()
		if n <= 12 do for m in rho_models do (
			rho_at m 0x10
			local ms = rho_find (rho_key f)
			if ms != 0 do (
				rho_at ms 4
				if (rho_short f) == n do appendIfUnique rigNames (rho_plain (rho_name m))
			)
		)
		for i = 1 to rho_aType.count where rho_aType[i] == -1693131404 and (rho_clipTracks i) == n + first do (
			if links[i] then append linked i
			else (
				local fit = false
				if n > 2 do (
					local p0 = rho_clipPart i 0 true
					local same = 0
					local total = 0
					for k = 1 to n where offs[k] != undefined do (
						total += 1
						if (distance p0[2][k + first][1] offs[k]) < size * 0.02 do same += 1
					)
					fit = total > 0 and same * 100 >= total * 45
				)
				if not fit and n <= 12 do (
					local cn = rho_plain (rho_name i)
					local taken = false
					for r in rigNames where (findString cn r) != undefined do taken = true
					if taken then fit = (findString cn own) != undefined
					else if head.count > 2 do (
						local w = rho_words (rho_name i)
						for k = 1 to w.count do (
							if w[k] == head do fit = true
							if k < w.count and w[k].count > 2 and (w[k] + w[k + 1]) == head do fit = true
						)
					)
				)
				if fit do append fitting i
			)
		)
	)
	local byName = for list in #(linked, fitting) collect (
		local rows = for i in list collect ((toLower (rho_name i)) + "|" + (i as string))
		sort rows
		for r in rows collect ((filterString r "|")[2] as integer)
	)
	join byName[1] byName[2]
	byName[1]
)
-- the skeleton made from a model in this session, if it is still in the scene
fn rho_rigOf mi = (
	local found = undefined
	if rho_rigs != undefined do for r in rho_rigs where r[1] == rho_aKey[mi] do (
		local alive = true
		for b in r[2] where not (isValidNode b) do alive = false
		if alive do found = r
	)
	found
)
fn rho_clearKeys rig = (
	for b in rig[2] do (
		b.pos.controller = linear_position()
		b.rotation.controller = linear_rotation()
		b.scale.controller = linear_scale()
	)
)
fn rho_bindPose rig = (
	rho_clearKeys rig
	for k = 1 to rig[2].count do rig[2][k].transform = rig[3][2][k]
)
-- keys every frame of a clip from frame "start" on; returns the last frame
fn rho_applyClip i rig start = (
	local f = rho_file
	rho_at i 0
	local seconds = rho_float f
	rho_at i 8
	local rec = rho_long f
	rho_at i (rec + 0x10)
	local fps = rho_float f
	if not (fps > 1.0 and fps < 1000.0) do fps = 30.0
	local pp = rho_clipPart i 0 false
	local rr = rho_clipPart i 1 false
	local ss = rho_clipPart i 2 false
	local bones = rig[2]
	local parents = rig[3][1]
	local scales = rig[3][3]
	local first = if rig[3][4] then 1 else 0
	local cnt = bones.count
	if pp[1].count < cnt + first do throw "This animation was made for another skeleton."
	local len = (seconds * fps + 0.5) as integer
	for g in #(pp, rr, ss) do for fr in g[1] do len = amax len fr[fr.count]
	for t = 0 to len do (
		-- as in the game, a joint's scale moves its children but is not passed on to them
		local root = matrix3 [1, 0, 0] [0, 1, 0] [0, 0, 1] [0, 0, 0]
		if rho_optRoot and first == 1 do (
			root = rho_quatTM (rho_sample rr[1][1] rr[2][1] t)
			root.row4 = rho_sample pp[1][1] pp[2][1] t
		)
		local wtm = #()
		local size = #()
		local goal = #()
		for k = 1 to cnt do (
			local q = k + first
			local m = rho_quatTM (rho_sample rr[1][q] rr[2][q] t)
			local o = rho_sample pp[1][q] pp[2][q] t
			local s = rho_sample ss[1][q] ss[2][q] t
			local p = parents[k] + 1
			if p < k then (
				m.row4 = o * size[p]
				m = m * wtm[p]
			)
			else (
				m.row4 = o
				m = m * root
			)
			append wtm m
			append size s
			append goal (matrix3 ((rho_cv m.row1) * (s.x * scales[k])) ((rho_cv m.row2) * (s.y * scales[k])) ((rho_cv m.row3) * (s.z * scales[k])) ((rho_cv m.row4) * rig[4]))
		)
		local now = start + t
		with animate on (
			at time now (
				for k = 1 to cnt do bones[k].transform = goal[k]
			)
		)
	)
	start + len
)
-- puts clips one after another on the timeline; returns what was placed as #(name, first frame, last frame)
fn rho_importClips mi clips progress = (
	local rig = rho_rigOf mi
	if rig == undefined do (
		rho_importModel mi
		rig = rho_rigOf mi
	)
	if rig == undefined do throw "This model has no skeleton."
	local placed = #()
	frameRate = 30
	rho_clearKeys rig
	local start = 0
	for k = 1 to clips.count do (
		if progress != undefined do progress.value = 100.0 * k / clips.count
		local last = rho_applyClip clips[k] rig start
		append placed #(rho_name clips[k], start, last)
		start = last + 1
	)
	animationRange = interval 0 (amax 1 placed[placed.count][3])
	sliderTime = 0
	placed
)

fn rho_importLevel progress = (
	local f = rho_file
	local ents = for i = 1 to rho_aType.count where rho_aType[i] == 1143579 or rho_aType[i] == -1353883103 or rho_aType[i] == -1654696689 collect i
	local cacheIdx = #()
	local cacheObj = #()
	local total = 0
	local keepSkin = rho_optSkin
	rho_optSkin = false
	local step = 0
	for e in ents where rho_aSize[e] >= 0x58 do (
		step += 1
		if progress != undefined do progress.value = 100.0 * step / ents.count
		rho_at e 0x50
		local mi = rho_find (rho_key f)
		if mi != 0 and rho_aType[mi] == -1518296760 do (
			rho_at e 0x10
			local v = for k = 1 to 9 collect (rho_float f)
			local cy = cos (radToDeg v[1])
			local sy = sin (radToDeg v[1])
			local cx = cos (radToDeg v[2])
			local sx = sin (radToDeg v[2])
			local cz = cos (radToDeg v[3])
			local sz = sin (radToDeg v[3])
			local my = #(cy, 0.0, sy, v[4], 0.0, 1.0, 0.0, v[5], -sy, 0.0, cy, v[6])
			local mx = #(1.0, 0.0, 0.0, 0.0, 0.0, cx, -sx, 0.0, 0.0, sx, cx, 0.0)
			local mz = #(cz, -sz, 0.0, 0.0, sz, cz, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)
			local ms = #(v[7], 0.0, 0.0, 0.0, 0.0, v[8], 0.0, 0.0, 0.0, 0.0, v[9], 0.0)
			local wtm = rho_mul (rho_mul (rho_mul my mx) mz) ms
			local n = 0
			for p in (rho_parts mi 0) do (
				local objName = (rho_name e) + "_" + (formattedPrint n format:"03d")
				n += 1
				local c = findItem cacheIdx p[1]
				local obj = undefined
				if c != 0 then (
					obj = instance cacheObj[c]
					obj.name = objName
				)
				else (
					obj = rho_buildMesh objName (rho_geometry p[1]) #()
					append cacheIdx p[1]
					append cacheObj obj
				)
				obj.transform = rho_nodeTM (rho_mul wtm p[2])
				total += 1
			)
		)
	)
	rho_optSkin = keepSkin
	total
)

-- ---------------------------------------------------------------- user interface
rollout rho_rollout "Ratatouille HO Importer" width:400 height:780 (
	button btnOpen "Open .ho archive..." width:380 height:28 align:#center
	label lblFile "No archive open" align:#left
	edittext edtFilter "Filter: " width:380 align:#left
	multiListBox lstModels "Models" width:380 height:18 align:#center
	checkbox chkTex "Textures" checked:true across:4
	checkbox chkSkin "Skeleton" checked:true
	checkbox chkNormals "Game normals" checked:true
	checkbox chkColors "Colours" checked:true
	spinner spnScale "Scale: " range:[0.0001, 1000, 1] type:#float fieldWidth:70 align:#left
	button btnSelected "Import selected" width:122 height:28 across:3
	button btnShown "Import all shown" width:122 height:28
	button btnLevel "Import level" width:122 height:28 tooltip:"Everything placed in the level, in position"
	multiListBox lstClips "Animations of the selected model" width:380 height:11 align:#center
	button btnClips "Import animations" width:122 height:28 across:3 tooltip:"Several are placed one after another on the timeline"
	button btnBind "Bind pose" width:122 height:28 tooltip:"Remove the animation from the selected model's skeleton"
	checkbox chkRoot "Root motion" offset:[10, 6] tooltip:"Keep the movement through space. Off: animations play in place"
	progressBar pbar "" width:380 height:12 align:#center

	fn refreshList = (
		local pat = "*" + edtFilter.text + "*"
		rho_shown = #()
		if rho_models != undefined do rho_shown = for i in rho_models where matchPattern (rho_name i) pattern:pat collect i
		lstModels.items = for i in rho_shown collect (rho_name i)
		rho_clips = #()
		lstClips.items = #()
	)
	fn currentModel = (
		local picked = for i in lstModels.selection collect i
		if picked.count == 1 and rho_shown != undefined and picked[1] <= rho_shown.count then rho_shown[picked[1]] else 0
	)
	fn refreshClips = (
		rho_clips = #()
		rho_scale = spnScale.value
		local mi = currentModel()
		if mi != 0 do (
			try (rho_clips = rho_clipsFor mi)
			catch (format "Animations: %\n" (getCurrentException()))
		)
		lstClips.items = for i in rho_clips collect (rho_name i)
	)
	fn readOptions = (
		rho_optRoot = chkRoot.checked
		rho_optTex = chkTex.checked
		rho_optSkin = chkSkin.checked
		rho_optNormals = chkNormals.checked
		rho_optColors = chkColors.checked
		rho_scale = spnScale.value
		rho_warn = #()
		-- options may have changed since the last import
		rho_matKeys = #()
		rho_matVals = #()
	)
	fn finish n = (
		pbar.value = 0
		for w in rho_warn do format "%\n" w
		local msg = (n as string) + " item(s) imported."
		if rho_warn.count > 0 do msg += "\n" + (rho_warn.count as string) + " problem(s), listed in the MAXScript Listener. First one:\n" + rho_warn[1]
		messageBox msg title:"Ratatouille HO Importer"
	)
	fn importList items = (
		if items.count == 0 then messageBox "Select at least one model first." title:"Ratatouille HO Importer"
		else (
			readOptions()
			local n = 0
			local allMade = #()
			-- Skin needs a live viewport while weights are set, so only freeze redraws for unskinned imports
			if not rho_optSkin do disableSceneRedraw()
			for k = 1 to items.count do (
				pbar.value = 100.0 * k / items.count
				try (
					join allMade (rho_importModel items[k])
					n += 1
				)
				catch (append rho_warn ((rho_name items[k]) + ": " + (getCurrentException())))
			)
			if not rho_optSkin do enableSceneRedraw()
			clearSelection()
			if allMade.count > 0 do (
				select allMade
				max zoomext sel
				clearSelection()
			)
			completeRedraw()
			finish n
		)
	)

	on btnOpen pressed do (
		local fn1 = getOpenFileName caption:"Open Ratatouille archive" types:"Ratatouille archive (*.ho)|*.ho|All files (*.*)|*.*|"
		if fn1 != undefined do (
			try (
				rho_open fn1
				rho_texDir = (getFilenamePath fn1) + (getFilenameFile fn1) + "_textures\\"
				lblFile.text = (filenameFromPath fn1) + ": " + (rho_models.count as string) + " models"
				refreshList()
			)
			catch (messageBox (getCurrentException()) title:"Ratatouille HO Importer")
		)
	)
	on edtFilter changed txt do refreshList()
	on lstModels doubleClicked i do importList #(rho_shown[i])
	on btnSelected pressed do importList (for i in lstModels.selection collect rho_shown[i])
	on btnShown pressed do (
		if rho_shown != undefined and rho_shown.count > 0 do (
			if rho_shown.count < 20 or (queryBox ("Import " + (rho_shown.count as string) + " models?") title:"Ratatouille HO Importer") do importList rho_shown
		)
	)
	on lstModels selectionEnd do refreshClips()
	on btnClips pressed do (
		local mi = currentModel()
		local want = for i in lstClips.selection collect rho_clips[i]
		if mi == 0 or want.count == 0 then messageBox "Select one model, then one or more of its animations." title:"Ratatouille HO Importer"
		else (
			readOptions()
			rho_optSkin = true
			local placed = #()
			try (
				if (rho_rigOf mi) == undefined do (
					local made = rho_importModel mi
					select made
					max zoomext sel
					clearSelection()
				)
				disableSceneRedraw()
				placed = rho_importClips mi want pbar
			)
			catch (append rho_warn (getCurrentException()))
			enableSceneRedraw()
			completeRedraw()
			pbar.value = 0
			for p in placed do format "% : frames % to %\n" p[1] p[2] p[3]
			for w in rho_warn do format "%\n" w
			if rho_warn.count > 0 then messageBox rho_warn[1] title:"Ratatouille HO Importer"
			else if placed.count > 1 do messageBox ((placed.count as string) + " animations placed one after another. Their frame ranges are listed in the MAXScript Listener.") title:"Ratatouille HO Importer"
		)
	)
	on btnBind pressed do (
		local mi = currentModel()
		local rig = if mi != 0 then rho_rigOf mi else undefined
		if rig == undefined then messageBox "Select a model you have imported with its skeleton." title:"Ratatouille HO Importer"
		else (
			rho_bindPose rig
			completeRedraw()
		)
	)
	on btnLevel pressed do (
		if rho_models == undefined then messageBox "Open an archive first." title:"Ratatouille HO Importer"
		else (
			readOptions()
			local n = 0
			disableSceneRedraw()
			try (n = rho_importLevel pbar)
			catch (append rho_warn (getCurrentException()))
			enableSceneRedraw()
			completeRedraw()
			finish n
		)
	)
	on rho_rollout close do (
		if rho_file != undefined do (
			try (fclose rho_file) catch ()
			rho_file = undefined
			rho_models = undefined
		)
	)
)
try (destroyDialog rho_rollout) catch ()
createDialog rho_rollout
