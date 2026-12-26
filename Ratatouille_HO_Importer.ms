/*
	Ratatouille (Xbox 360) .ho importer for 3ds Max
	Imports models, skeletons, skin weights, UVs, the game's own normals and textures.

	Install: Scripting > Run Script... and pick this file (or drop it onto a viewport).
	Works on the archive directly; no other program is needed.  Written for 3ds Max 2012 and later.
*/

global rho_file, rho_path, rho_index, rho_aType, rho_aOff, rho_aSize, rho_aKey, rho_names
global rho_models, rho_shown, rho_texDir, rho_texDone, rho_matCache, rho_scale, rho_warn, rho_rollout
global rho_optTex, rho_optSkin, rho_optNormals, rho_optColors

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
	rho_texDone = dotNetObject "System.Collections.Hashtable"
	rho_matCache = dotNetObject "System.Collections.Hashtable"
	rho_warn = #()
	if (rho_long f) != 1212498458 do throw "This is not an Xbox 360 .ho archive."
	rho_seek f 0x83C
	local base = (rho_long f) * 2048
	rho_seek f base
	if (rho_long f) != 1397048148 do throw "The archive's section directory was not found."
	local layerCount = rho_long f
	-- asset types that matter for models; everything else is skipped
	local wanted = #(-1518296760, -1955969773, 439083422, 1367287305, -1302649774, -1840087988, -374721278, 1303811902, -1009816539, -533909103, 1143579, -1353883103, -1654696689)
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

-- returns #(file name, has alpha) or undefined
fn rho_texture akey = (
	if rho_texDone.ContainsKey akey then rho_texDone.Item[akey]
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
				result = #(outName, fmt == 20)
			)
			else append rho_warn ("Texture " + (rho_name i) + " uses an unsupported format and was skipped.")
		)
		rho_texDone.Add akey result
		result
	)
)

-- ---------------------------------------------------------------- materials
fn rho_effectString eff pos = (
	rho_at eff pos
	readString rho_file
)
fn rho_material akey = (
	if rho_matCache.ContainsKey akey then rho_matCache.Item[akey]
	else (
		local f = rho_file
		local i = rho_find akey
		rho_at i 0
		local eff = rho_find (rho_key f)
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
							if t[2] do (
								local om = bitmapTexture filename:t[1] name:((getFilenameFile t[1]) + "_alpha")
								om.monoOutput = 1
								om.rgbOutput = 1
								mtl.opacityMap = om
								mtl.twoSided = true
							)
							showTextureMap mtl mtl.diffuseMap true
						)
						else (
							local bmt = bitmapTexture filename:t[1] name:(getFilenameFile t[1])
							-- data textures must not be gamma corrected; older versions of Max do not know the option
							try (bmt.bitmap = openBitmap t[1] gamma:1.0) catch ()
							if texName[k] == "specularMap" then mtl.specularMap = bmt
							else (
								local nb = normal_bump()
								nb.normal_map = bmt
								nb.mult_spin = bump
								mtl.bumpMap = nb
								mtl.bumpMapAmount = 100
							)
						)
					)
				)
			)
		)
		rho_matCache.Add akey mtl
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
	msh.material = rho_material g[9]
	if (rho_optNormals and g[3].count == nv) or boneNodes.count > 0 do (
		max modify mode
		select msh
	)
	if rho_optNormals and g[3].count == nv do (
		addModifier msh (edit_normals()) ui:off
		local en = msh.edit_normals
		en.makeExplicit selection:#{1..(en.getNumNormals())}
		local ids = #{}
		for v = 1 to nv do (
			ids = #{}
			en.convertVertexSelection #{v} &ids
			for id in ids do en.setNormal id g[3][v]
		)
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
fn rho_inverseRigid m = (
	-- bind matrices are rotations plus a translation
	local r = #(m[1], m[5], m[9], 0.0, m[2], m[6], m[10], 0.0, m[3], m[7], m[11], 0.0)
	for i = 0 to 2 do r[4 * i + 4] = -(r[4 * i + 1] * m[4] + r[4 * i + 2] * m[8] + r[4 * i + 3] * m[12])
	r
)

fn rho_skeleton si modelName = (
	local f = rho_file
	rho_at si 4
	local cnt = rho_short f
	rho_at si 0x10
	local par = rho_long f
	rho_long f
	local mats = rho_long f
	rho_at si par
	local parents = for k = 1 to cnt collect (rho_byte f)
	rho_at si mats
	local tms = for k = 1 to cnt collect (rho_boneTM (rho_inverseRigid (rho_readMatrix f)))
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
		bn.name = modelName + "_Bone_" + (formattedPrint (k - 1) format:"03d")
		bn.width = siz * 0.008
		bn.height = siz * 0.008
		bn.transform = tms[k]
		bn.wireColor = color 230 150 60
		bn.setBoneEnable false 0
		append bones bn
	)
	for k = 1 to cnt where parents[k] < k - 1 do bones[k].parent = bones[parents[k] + 1]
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
	if rho_optSkin and si != 0 do boneNodes = rho_skeleton si modelName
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
rollout rho_rollout "Ratatouille HO Importer" width:400 height:610 (
	button btnOpen "Open .ho archive..." width:380 height:28 align:#center
	label lblFile "No archive open" align:#left
	edittext edtFilter "Filter: " width:380 align:#left
	multiListBox lstModels "Models" width:380 height:22 align:#center
	checkbox chkTex "Textures" checked:true across:4
	checkbox chkSkin "Skeleton" checked:true
	checkbox chkNormals "Game normals" checked:true
	checkbox chkColors "Colours" checked:true
	spinner spnScale "Scale: " range:[0.0001, 1000, 1] type:#float fieldWidth:70 align:#left
	button btnSelected "Import selected" width:122 height:28 across:3
	button btnShown "Import all shown" width:122 height:28
	button btnLevel "Import level" width:122 height:28 tooltip:"Everything placed in the level, in position"
	progressBar pbar "" width:380 height:12 align:#center

	fn refreshList = (
		local pat = "*" + edtFilter.text + "*"
		rho_shown = #()
		if rho_models != undefined do rho_shown = for i in rho_models where matchPattern (rho_name i) pattern:pat collect i
		lstModels.items = for i in rho_shown collect (rho_name i)
	)
	fn readOptions = (
		rho_optTex = chkTex.checked
		rho_optSkin = chkSkin.checked
		rho_optNormals = chkNormals.checked
		rho_optColors = chkColors.checked
		rho_scale = spnScale.value
		rho_warn = #()
		-- options may have changed since the last import
		rho_matCache = dotNetObject "System.Collections.Hashtable"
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
			if allMade.count > 0 do select allMade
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
