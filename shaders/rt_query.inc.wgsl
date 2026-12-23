  // 하드웨어 광선 질의 (VK_KHR_ray_query). 빌드(cmake/RayQueryShader.cmake)와 셰이더 고쳐 보기가 rt_trace 안의
  // "rt sw begin … rt sw end" 자리를 이 조각으로 바꾼 네이티브 전용 판을 하나 더 만든다. 혼자서는 돌지 않는다.
  // 입력: o·d·tmax·any_hit, ibase(인스턴스 기록 시작), rt_accel(binding 18: 위층 가속 구조, 인스턴스 번호 = 기록 순서)
  // 출력: h.hit·h.t와 best_tri·best_inst·best_b. 불투명하지 않은 메시(오려 내기·물·유리)만 후보로 와서 rt_alpha_ok가 고른다
  var rq: ray_query;
  rayQueryInitialize(&rq, rt_accel, RayDesc(select(RAY_FLAG_NONE, RAY_FLAG_TERMINATE_ON_FIRST_HIT, any_hit), 0xffu, 0.0, tmax, o, d));
  loop {
    if (!rayQueryProceed(&rq)) { break; }
    let c = rayQueryGetCandidateIntersection(&rq);
    if (c.kind != RAY_QUERY_INTERSECTION_TRIANGLE) { continue; }
    let base = bitcast<u32>(rt_top[ibase + c.instance_custom_data * 4u + 3u].y);
    if (rt_alpha_ok(base + c.primitive_index, c.barycentrics)) { rayQueryConfirmIntersection(&rq); }
  }
  let found = rayQueryGetCommittedIntersection(&rq);
  if (found.kind == RAY_QUERY_INTERSECTION_TRIANGLE) {
    h.hit = true;
    h.t = found.t;
    best_inst = ibase + found.instance_custom_data * 4u;
    best_tri = bitcast<u32>(rt_top[best_inst + 3u].y) + found.primitive_index;
    best_b = found.barycentrics;
  }
