// Apple's compiler for the M1 crashes on the usual Metal text of this one, so the library has to try a second form.
// Random program 103 of seed 3 (tests/native/run_random.sh).
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> arr: array<u32, 8>;

fn f1(a0: vec3<i32>, p: ptr<function, u32>) -> u32 {
    var local = *p;
    var v2: vec2<i32> = (min(vec2<i32>(a0[local & 1u], a0[inp[59] & 1u]), vec2<i32>(bitcast<i32>(inp[229]), a0.z)) % (vec2<i32>(bitcast<i32>(inp[126])) ^ vec2<i32>(a0[local & 1u], a0[local & 1u])));
    for (var n3 = 0u; n3 < 4u; n3++) {
        var v4: vec2<i32> = (bitcast<vec2<i32>>(vec2<u32>(local, local)) * (v2 * v2));
        var v5: i32 = i32((local & local));
        let l6: vec3<i32> = a0;
    }
    var n7 = 0u;
    loop {
        var n8 = 0u;
        loop {
            var v9: vec2<i32> = extractBits(vec2<i32>(v2.y), (inp[12] ^ n7), inp[106]);
            v9.y ^= ((bitcast<i32>(inp[255]) ^ bitcast<i32>(inp[146])) | (a0.z | a0.y));
            v9 += select(min(select(vec2<i32>(i32(3), i32(255)), v2, (n8 == 31u)), select(v2, v9, (bitcast<i32>(inp[210]) <= bitcast<i32>(inp[202])))), (max(v9, v2) >> ((vec2<u32>(inp[157]) ^ vec2<u32>(n8, inp[184])) & vec2(31u))), ((inp[189] & n8) == clamp(local, (inp[0] ^ n7), inp[227])));
            if (local > n7) { return (2147549183u % (inp[120] ^ inp[57])); }
            continuing {
                n8++;
                break if n8 >= 2u;
            }
        }
        let l10: vec4<u32> = vec4<u32>(local, local, n7, n7);
        continuing {
            n7++;
            break if n7 >= 5u;
        }
    }
    *p = local;
    return select((local * local), (100u / inp[195]), (a0.y >= i32((-5))));
}

@compute @workgroup_size(1)
fn main() {
    let id = inp[74];
    var m0 = i32(i32(inp[86]));
    var m1 = u32(u32(inp[177]));
    var m2 = vec2<i32>(i32(inp[85]), i32(inp[80]));
    var m3 = vec2<u32>(u32(inp[99]), u32(inp[31]));
    var m4 = vec3<i32>(i32(inp[89]), i32(inp[172]), i32(inp[157]));
    var m5 = vec3<u32>(u32(inp[7]), u32(inp[176]), u32(inp[68]));
    var m6 = vec4<i32>(i32(inp[42]), i32(inp[85]), i32(inp[106]), i32(inp[85]));
    var m7 = vec4<u32>(u32(inp[250]), u32(inp[148]), u32(inp[73]), u32(inp[182]));
    var v11: u32 = extractBits(clamp(id, inp[139], (inp[68] ^ m5.z)), inp[90], inp[10]);
    if (extractBits(m0, (inp[152] ^ m3[id & 1u]), (inp[165] ^ m1)) > bitcast<i32>(m5[id & 1u])) {
        m3 = ((min(m3, m3) >> (vec2<u32>(inp[33]) & vec2(31u))) ^ ((m3 | m3) | (m3 & m3)));
        let l12: u32 = (f1(vec3<i32>(m2.y, m0, i32(0i)), &m1) | (id << (inp[102] & 31u)));
    } else {
        let l13: vec4<i32> = ((m2 ^ m2)).yyxy;
    }
    if (select(inp[254], id, (m0 >= m0)) > (m5.z | m1)) {
        var v14: vec3<u32> = select(vec3<u32>(v11), (m5 + m5), all(vec3<u32>(inp[114], id, m1) < vec3<u32>(v11, m7[m1 & 1u], m1)));
        m1 -= ((f1(m4, &m1) >> ((inp[12] ^ v11) & 31u)) << ((inp[216] ^ (m1 % inp[22])) & 31u));
    } else {
        for (var n15 = 0u; n15 < 4u; n15++) {
            var n16 = 0u;
            loop {
                arr[(v11 * v11) & 7u] = u32((m0 / bitcast<i32>(inp[171])));
                m0 ^= select((select(m0, m0, (m0 < m0)) ^ (m0 % bitcast<i32>(inp[24]))), (firstTrailingBit(m0) | select(m0, m0, (n16 <= n15))), (extractBits(n15, (inp[214] ^ id), (inp[118] ^ id)) >= insertBits(id, id, inp[169], (inp[82] ^ v11))));
                continuing {
                    n16++;
                    break if n16 >= 2u;
                }
            }
            m7.x = extractBits(dot(m7, m7), inp[115], inp[176]);
            var n17 = 0u;
            loop {
                m0 ^= (extractBits((m0 | m0), inp[173], inp[45]) >> ((inp[192] ^ f1(m4, &m1)) & 31u));
                m6.z *= m6[v11 & 1u];
                var v18: u32 = (max(v11, v11) % (inp[227] ^ m1));
                let l19: vec3<u32> = clamp((vec3<u32>(n15, m7.w, id) ^ vec3<u32>(m3.y, v11, 33u)), (vec3<u32>(inp[240]) ^ m5), vec3<u32>(inp[211]));
                continuing {
                    n17++;
                    break if n17 >= 5u;
                }
            }
            let l20: i32 = (i32(n15) | firstLeadingBit(m0));
        }
        arr[dot(m5, m5) & 7u] ^= select(f1(vec3<i32>(m0, m0, bitcast<i32>(inp[145])), &v11), firstLeadingBit(id), (m0 > m6.w));
    }
    var v21: i32;
    m3 &= extractBits((vec2<u32>(m2) / (vec2<u32>(inp[240]) ^ m3)), inp[46], (inp[236] ^ (m1 & id)));
    var v22: vec2<i32> = (min(m2, m2) << ((vec2<u32>(inp[197]) ^ m3) & vec2(31u)));
    m2 -= abs(((v22 & v22) & min(v22, vec2<i32>(m0, m0))));
    m7.y *= extractBits((id | m1), (inp[248] ^ id), (inp[181] ^ m1));
    v22 |= clamp(select((v22 + vec2<i32>(m0)), clamp(v22, vec2<i32>(bitcast<i32>(inp[70])), vec2<i32>(bitcast<i32>(inp[145]))), ((m1 != id) | (m4.y > m0))), (vec2<i32>(bitcast<i32>(inp[238])) ^ (m2 - v22)), (vec2<i32>(bitcast<i32>(inp[73])) ^ clamp(vec2<i32>(m0, m0), (vec2<i32>(bitcast<i32>(inp[98])) ^ v22), vec2<i32>(bitcast<i32>(inp[37])))));
    var v23: vec2<i32> = ((m2 - vec2<i32>(m2[m1 & 1u], m0)) / vec2<i32>(bitcast<i32>(inp[190])));
    let l24: vec3<u32> = min(m5, select(m5, m5, (bitcast<i32>(inp[185]) == m4.z)));
    var v25: vec3<u32> = ((m5 / (vec3<u32>(inp[216]) ^ l24)) | (l24 - vec3<u32>(m1, m1, m1)));
    var v26: i32 = max((m0 - m0), select(m0, m0, (m1 >= id)));
    m7 += (((m7 - m7) % (vec4<u32>(inp[163]) ^ m7)) >> ((vec4<u32>(inp[16]) ^ (m7 % vec4<u32>(inp[134]))) & vec4(31u)));
    var n27 = 0u;
    loop {
        m0 += (countLeadingZeros((v26 - v26)) % (bitcast<i32>(inp[165]) ^ (m0 << (inp[155] & 31u))));
        for (var n28 = 0u; n28 < 3u; n28++) {
            var v29: vec3<u32>;
            m0 &= (extractBits((m0 / (bitcast<i32>(inp[85]) ^ i32((-255)))), (inp[131] ^ n28), (inp[10] ^ n28)) % (bitcast<i32>(inp[148]) ^ extractBits(m0, inp[169], (inp[158] ^ 2147483655u))));
            var v30: vec2<u32> = ((m7 / vec4<u32>(inp[80]))).wx;
            m0 |= ((v26 << ((inp[97] ^ m1) & 31u)) - dot(select(vec2<i32>(m0, v26), m2, (m0 == m0)), (vec2<i32>(v26) & m2)));
        }
        if ((m3.x >= m1) || (n27 >= id)) {
            var v31: i32 = insertBits((bitcast<i32>(inp[127]) << (inp[53] & 31u)), max(v26, m0), (inp[216] ^ m1), (inp[45] ^ n27));
            let l32: vec3<i32> = (vec3<i32>(i32((-1504995477)), m0, v26) ^ max(m4, m4));
            if (select(id, m1, (bitcast<i32>(inp[255]) < i32(0))) > min(id, m1)) {
                var v33: vec2<i32> = vec2<i32>((m3 << ((vec2<u32>(inp[211]) ^ m3) & vec2(31u))));
                let l34: vec2<u32> = vec2<u32>(m2);
                var v35: vec3<u32> = ((m5 ^ m5) + (m5 >> (vec3<u32>(inp[63]) & vec3(31u))));
            }
        } else {
            for (var n36 = 0u; n36 < 4u; n36++) {
                if (m0 != m0) { break; }
                m5 |= bitcast<vec3<u32>>(((m4 | m4) ^ (m2).xxy));
            }
            var v37: i32 = ((m0 / (bitcast<i32>(inp[110]) ^ m0)) | v26);
            arr[(id - id) & 7u] ^= insertBits((m1 >> ((inp[122] ^ m1) & 31u)), (m1 % inp[10]), (inp[4] ^ n27), (inp[101] ^ m5.y));
            var v38: u32 = ((n27 ^ m5[id & 1u]) - reverseBits(m1));
        }
        var v39: vec3<i32> = min((m4 << (vec3<u32>(inp[251]) & vec3(31u))), (m4 ^ vec3<i32>(v26, v26, v26)));
        continuing {
            n27++;
            break if n27 >= 4u;
        }
    }
    out[0] = bitcast<u32>(id);
    out[1] = bitcast<u32>(m0);
    out[2] = bitcast<u32>(m1);
    out[3] = bitcast<u32>(m2.x);
    out[4] = bitcast<u32>(m2.y);
    out[5] = bitcast<u32>(m3.x);
    out[6] = bitcast<u32>(m3.y);
    out[7] = bitcast<u32>(m4.x);
    out[8] = bitcast<u32>(m4.y);
    out[9] = bitcast<u32>(m4.z);
    out[10] = bitcast<u32>(m5.x);
    out[11] = bitcast<u32>(m5.y);
    out[12] = bitcast<u32>(m5.z);
    out[13] = bitcast<u32>(m6.x);
    out[14] = bitcast<u32>(m6.y);
    out[15] = bitcast<u32>(m6.z);
    out[16] = bitcast<u32>(m6.w);
    out[17] = bitcast<u32>(m7.x);
    out[18] = bitcast<u32>(m7.y);
    out[19] = bitcast<u32>(m7.z);
    out[20] = bitcast<u32>(m7.w);
    for (var i = 0u; i < 8u; i++) { out[21u + i] = arr[i]; }
}
