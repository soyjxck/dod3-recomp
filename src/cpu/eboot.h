/* The EBOOT this build is lifted from, and every address in it that the
 * port's own code knows.
 *
 *   DOD3_EBOOT=101  the 1.01 update (recompiled_101/): the default, and
 *                   the version the port is built and tested for
 *   DOD3_EBOOT=100  BLUS31197 1.00, the disc (recompiled/), beside it:
 *                   cmake -B build_100 -G Ninja -DDOD3_EBOOT=100
 *                   (kept for comparison; not maintained)
 *
 * 1.01 is the same compiler's build of the same code with ~450 functions
 * changed (the Japanese voice DLC, French text, a few fixes), so most code
 * moved rather than changed. Its column was found with
 * tools/eboot_diff.py (1.00 -> 1.01 function map), tools/addr_map.py
 * (code addresses; each checked to sit in code that did not change) and
 * tools/data_map.py (data addresses, from the code that forms them).
 *
 * The SPU side needs nothing here: the 40 SPU programs and both raw SPURS
 * jobs are byte-identical in 1.01, and the runtime finds them by content.
 * libsre's lift (tools/gen_libsre.py) is the firmware module at its own
 * base, not the EBOOT's copy. */
#ifndef DOD3_EBOOT_H
#define DOD3_EBOOT_H

#ifndef DOD3_EBOOT
#define DOD3_EBOOT 101
#endif

#if DOD3_EBOOT == 101
#define DOD3_EBOOT_NAME "1.01"
/* lifted functions the port calls or replaces */
#define DOD3_FN_GC_REACH               func_00EE7728 /* FArchiveRealtimeGC reachability (src/patches/gc_native.cpp) */
#define DOD3_FN_GC_REACH_LIFTED        func_00EE7728_lifted
#define DOD3_FN_COLLECT_GARBAGE        func_000C1E50
#define DOD3_FN_COLLECT_GARBAGE_LIFTED func_000C1E50_lifted
#define DOD3_FN_PERIODIC_GC            func_0041C170
#define DOD3_FN_COLLISION_TEST         func_00272E58 /* src/cpu/hot.cpp */
#define DOD3_FN_COLLISION_TEST_LIFTED  func_00272E58_lifted
#define DOD3_FN_GET_MAX_TICK_RATE      func_00424380 /* UGameEngine::GetMaxTickRate, the title's own */
#define DOD3_FN_PROCESS_ASYNC_LOADING  func_0005E59C /* UObject::ProcessAsyncLoading (src/patches/load_idle.cpp) */
#define DOD3_FN_APP_REALLOC            func_0001028C
#define DOD3_FN_EXEC_GETSTRING         func_0145E274 /* USqex03DataMessage::execGetString */
#define DOD3_FN_EXEC_BRIDGE            func_013F43A0 /* USqex03GameOption::execUpdateDisplayParam */
#define DOD3_FN_GMALLOC_CREATE         func_008EBD40
#define DOD3_FN_TARRAY_ADDITEM         func_00ECEF6C
#define DOD3_FN_GC_PREPARE             func_000C1D48
#define DOD3_FN_GC_REACH_A             func_00EE7550
#define DOD3_FN_GC_REACH_B             func_00EE75F8
#define DOD3_FN_APP_ERRORF             func_00012538
#define DOD3_FN_TREE_CREATE_PROXY      func_00817FD4 /* USpeedTreeComponent::CreateSceneProxy (patches/sysset.cpp) */
#define DOD3_FN_CANVAS_PROJECT         func_00643480 /* UCanvas::execProject (patches/hud_aspect.cpp) */
#define DOD3_FN_HUD_CALC_TRANSFORM     func_009DEAB8 /* ASqex03GameHUD::CalcTransformPosition (patches/hud_aspect.cpp) */
#define DOD3_FN_SONG_JUDGE             func_0091D8F0 /* the note judge of branch D's final song (patches/song_autoplay.cpp) */
#define DOD3_FN_SONG_PLACE             func_0091DBE0 /* that note drawn on its way to the hit (patches/song_prompt.cpp) */
#define DOD3_FN_SET_DEPTH_OF_FIELD     func_00A54554 /* the title's own switches of FSystemSettings (patches/sysset.cpp) */
#define DOD3_FN_SET_MOTION_BLUR        func_00A54578
#define DOD3_FN_FLIP_DEPTH_OF_FIELD    func_00A54720
#define DOD3_FN_FLIP_MOTION_BLUR       func_00A5474C
#define DOD3_FN_DRAGON_SHOOTING_CURSOR func_009D26F8 /* ASqex03GamePawnPlayerDragon::UpdateShootingCursor (patches/dragon_cursor.cpp) */
#define DOD3_FN_ARCHIVE_ASYNC_SERIALIZE func_00141420 /* FArchiveAsync::Serialize, the package loader's reads (patches/archive_native.cpp) */
#define DOD3_FN_LINKER_SERIALIZE       func_0014A32C /* FLinkerLoad::Serialize: Loader->Serialize (patches/archive_native.cpp) */
#define DOD3_FN_LINKER_NAME            func_0014A62C /* FLinkerLoad::operator<<(FName&), the FArchive's thunk (patches/archive_native.cpp) */
#define DOD3_FN_GAUGE_SET              func_0095B0CC /* a pawn's gauge set, clamped to its range (patches/cheats.cpp) */
#define DOD3_FN_ITEM_REMOVE            func_00A6C560 /* the inventory's RemoveItem(id, count) (patches/cheats.cpp) */
#define DOD3_FN_TIME_LIMIT_TICK        func_009F3ED8 /* a mission's time limit counting down (patches/cheats.cpp) */
#define DOD3_FN_INT_POST_DECREMENT     func_000ECFE8 /* UObject::execSubtractSubtract_Int, the script's `i--` (patches/cheats.cpp) */
#define DOD3_FN_PAWN_STEP              func_009533C4 /* a pawn's 1/60 s step: its move algorithms (patches/pawn_step.cpp) */
#define DOD3_FN_PAWN_STEP_MOVE         func_00954200 /* the step's move into the frame's, times its weight */
#define DOD3_FN_PROJECTILE_UPDATE      func_00A4A5F8 /* a projectile's update, with its range rule (patches/projectile_expiry.cpp) */
#define DOD3_FN_MODE_UPDATE            func_00986C40 /* a pawn's mode update: the Intoner gauge's drain (patches/gauge_drain.cpp) */
#define DOD3_FN_PAWN_RATE              func_00959B28 /* one of a pawn's rates (r4) */
#define DOD3_FN_GAUGE_CHANGE           func_0095BA40 /* a pawn's gauge (r4) changed by f1 */
#define DOD3_FN_PAWN_FRAME_MOVE        func_00955740 /* a pawn's frame move, with the push away from its camera (patches/camera_push.cpp) */
#define DOD3_FN_PAWN_TICK              func_005275D4 /* APawn::Tick (vtable +0x194, all 70 pawn classes; input/freecam.cpp's freeze) */
#define DOD3_FN_TEXT_REVEAL            func_009FCB78 /* a text's letters uncovered, one call a frame (patches/text_reveal.cpp) */
#define DOD3_FN_SHOOTING_CURSOR_ON     func_0096B9A8 /* ASqex03GamePawn::IsEnableShootingCursor */
#define DOD3_FN_UBER_CREATE_PROXY      func_00306728 /* UUberPostProcessEffect::CreateSceneProxy (patches/sysset.cpp) */
#define DOD3_FN_DOFBLOOM_CREATE_PROXY  func_001B1B64 /* UDOFAndBloomEffect::CreateSceneProxy */
#define DOD3_FN_HUD_BLOOD_DRAW         func_009E5150 /* USqex03GameHUDBlood::Draw (patches/sysset.cpp) */
#define DOD3_FN_HUD_DYING_UPDATE       func_009E8028 /* USqex03GameHUDDying::Update */
#define DOD3_FN_HUD_CHAIN_DRAW         func_009E5BB0 /* USqex03GameHUDChain::Draw: the combo counter (patches/sysset.cpp) */
#define DOD3_FN_LUT_PUSH               func_0019B658 /* FLUTBlender::PushLUT(UTexture*, float) (photomode/postfx.cpp) */
/* code addresses */
#define DOD3_A_EXEC_GETSTRING    0x0145E274u
#define DOD3_A_EXEC_BRIDGE       0x013F43A0u
#define DOD3_A_FAST_POLL_LR      0x008B0D18u /* the render thread's fence poll */
#define DOD3_A_RT_IDLE_POLL_LR   0x000B4464u /* the render thread's command-ring poll (func_000B4438) */
#define DOD3_A_PERIODIC_GC_RET   0x0041C1C8u
#define DOD3_A_LIMITER_SLEEP_RET 0x008EDE80u
#define DOD3_A_INFLATE_PUSH_LR   0x00AC8768u /* edgeZlibAddInflateQueueElement's LFQueue push */
#define DOD3_GC_CODE_SHIFT       0x11F0u /* func_00EE6538 and its constants, 1.00 -> 1.01 */
/* data */
#define DOD3_A_FPS_NUMERATOR        0x008EDBCCu /* 1.0f in the frame limiter */
#define DOD3_A_GENGINE              0x01999164u
#define DOD3_A_GOBJ_ASYNC_PACKAGES  0x01A0C2A0u /* GObjAsyncPackages, a TArray: data, num, max (src/patches/load_idle.cpp) */
#define DOD3_A_RENDER_IDLE_TICK_HZ  0x01991234u /* GRenderingThreadMaxIdleTickFrequency (40.0f) */
#define DOD3_A_SHA_TABLE_LO         0x019AD000u
#define DOD3_A_SHA_TABLE_HI         0x019AD480u
#define DOD3_A_GNATIVES             0x019BF2F0u
#define DOD3_A_GWORLD               0x0199B880u
#define DOD3_A_GNAMES               0x019C81E8u /* FName::Names, a TArray of FNameEntry* (photomode/) */
#define DOD3_A_GOBJOBJECTS          0x01A0C234u /* TArray<UObject*>: data, num */
#define DOD3_A_GOBJ_FIRST_GC_INDEX  0x01A0C2BCu
#define DOD3_A_GC_VISIT_COUNTER     0x019C80ECu
#define DOD3_A_PERM_OBJ_START       0x019907CCu
#define DOD3_A_PERM_OBJ_END         0x019907D0u
#define DOD3_A_GMALLOC              0x0197FFA0u
#define DOD3_A_GERROR               0x0197FF84u
#define DOD3_A_GC_ERROR_FMT         0x01639D0Cu
#define DOD3_A_SYSTEM_SETTINGS_DATA 0x01A12D8Cu /* GSystemSettings + 4 (src/patches/sysset.cpp) */
#define DOD3_A_TREE_CREATE_PROXY    0x00817FD4u
#define DOD3_A_CANVAS_PROJECT       0x00643480u
#define DOD3_A_HUD_CALC_TRANSFORM   0x009DEAB8u
#define DOD3_A_SONG_JUDGE           0x0091D8F0u
#define DOD3_A_SONG_PLACE           0x0091DBE0u
#define DOD3_A_SET_DEPTH_OF_FIELD   0x00A54554u
#define DOD3_A_SET_MOTION_BLUR      0x00A54578u
#define DOD3_A_FLIP_DEPTH_OF_FIELD  0x00A54720u
#define DOD3_A_FLIP_MOTION_BLUR     0x00A5474Cu
#define DOD3_A_DRAGON_SHOOTING_CURSOR 0x009D26F8u
#define DOD3_A_UBER_CREATE_PROXY    0x00306728u
#define DOD3_A_DOFBLOOM_CREATE_PROXY 0x001B1B64u
#define DOD3_A_HUD_BLOOD_DRAW       0x009E5150u
#define DOD3_A_HUD_DYING_UPDATE     0x009E8028u
/* USqex03GameHUDChain's vtable 0x0173DCC8 (88 slots): Update 0x154, Draw
 * 0x158, SetChainInfo 0x15C -- the slots its exec thunks call (execDraw is
 * the shared slot-0x158 thunk 0x010DE6A8, execSetChainInfo 0x0149E880 calls
 * 0x15C); the HUD classes' vtables lie in their names' order, Chain's
 * between BossName's (87 slots) and ChanceCursor's. */
#define DOD3_A_HUD_CHAIN_DRAW       0x009E5BB0u
#define DOD3_O_HUD_DYING_ALPHA      0xB4u   /* USqex03GameHUDDying: m_fFrameColor */
#define DOD3_O_DOF_PROXY_BLUR_NEAR  0x14u   /* FDOFPostProcessSceneProxy: MaxNearBlurAmount (MaxFar at +0x1C) */
/* the photo mode's post-processing (photomode/postfx.cpp): FDOFAndBloomPostProcessSceneProxy
 * (its constructor func_001B1770, 0x70 bytes) ... */
#define DOD3_O_DOF_PROXY_FALLOFF       0x08u /* float FalloffExponent */
#define DOD3_O_DOF_PROXY_BLUR_KERNEL   0x0Cu /* float BlurKernelSize */
#define DOD3_O_DOF_PROXY_BLOOM_KERNEL  0x10u /* float BlurBloomKernelSize */
#define DOD3_O_DOF_PROXY_BLUR_MIN      0x18u /* float MinBlurAmount */
#define DOD3_O_DOF_PROXY_BLUR_FAR      0x1Cu /* float MaxFarBlurAmount */
#define DOD3_O_DOF_PROXY_FOCUS_TYPE    0x20u /* u8 FocusType (0 distance, 1 position) */
#define DOD3_O_DOF_PROXY_FOCUS_RADIUS  0x24u /* float FocusInnerRadius */
#define DOD3_O_DOF_PROXY_FOCUS_DIST    0x28u /* float FocusDistance */
#define DOD3_O_DOF_PROXY_BLOOM_SCALE   0x38u /* float BloomScale */
#define DOD3_O_DOF_PROXY_BLOOM_THRESH  0x3Cu /* float BloomThreshold */
#define DOD3_O_DOF_PROXY_BLOOM_TINT    0x40u /* FLinearColor BloomTint */
/* ... and FUberPostProcessSceneProxy (CreateSceneProxy func_00306728, 0x124 bytes) */
#define DOD3_O_UBER_PROXY_SHADOWS      0x70u  /* FVector SceneShadows (0,0,0 is none) */
#define DOD3_O_UBER_PROXY_HIGHLIGHTS   0x7Cu  /* FVector SceneHighLights (1,1,1 is none; never 0) */
#define DOD3_O_UBER_PROXY_MIDTONES     0x88u  /* FVector SceneMidTones (1,1,1 is none; never 0) */
#define DOD3_O_UBER_PROXY_DESAT        0x94u  /* float SceneDesaturation */
#define DOD3_O_UBER_PROXY_COLORIZE     0x98u  /* FVector SceneColorize (1,1,1 is none) */
#define DOD3_O_UBER_PROXY_LUT_TEX_DATA 0xBCu  /* FLUTBlender::LUTTextures.Data */
#define DOD3_O_UBER_PROXY_LUT_CHANGED  0xD4u  /* FLUTBlender::bHasChanged (the word's top bit) */
#define DOD3_O_UBER_PROXY_BLOOM_SCALES 0x104u /* float[3] the bloom's small, medium, large sizes */
#define DOD3_O_UBER_PROXY_MOTION_BLUR  0x110u /* u32 bEnableMotionBlur */
#define DOD3_O_UBER_PROXY_SCENE_EFFECT 0x118u /* u32 bEnableSceneEffect */
#define DOD3_A_ARCHIVE_ASYNC_SERIALIZE 0x00141420u
#define DOD3_A_LINKER_SERIALIZE       0x0014A32Cu
#define DOD3_A_LINKER_NAME            0x0014A62Cu
#define DOD3_A_GAUGE_SET              0x0095B0CCu
#define DOD3_A_ITEM_REMOVE            0x00A6C560u
#define DOD3_A_TIME_LIMIT_TICK        0x009F3ED8u
#define DOD3_A_INT_POST_DECREMENT     0x000ECFE8u
#define DOD3_A_GPROPERTY              0x0197FFB4u /* the script VM's GProperty: the property of the variable last reached ... */
#define DOD3_A_GPROPADDR              0x0197FFD4u /* ... and GPropAddr, where that variable is */
#define DOD3_O_OBJECT_NAME            0x2Cu /* UObject::Name: an index into FName::Names, and a number */
#define DOD3_A_PAWN_STEP              0x009533C4u
#define DOD3_A_PAWN_STEP_MOVE         0x00954200u
#define DOD3_A_PROJECTILE_UPDATE      0x00A4A5F8u
#define DOD3_A_MODE_UPDATE            0x00986C40u
#define DOD3_A_PAWN_RATE              0x00959B28u
#define DOD3_A_GAUGE_CHANGE           0x0095BA40u
#define DOD3_A_PAWN_FRAME_MOVE        0x00955740u
#define DOD3_A_PAWN_TICK              0x005275D4u
#define DOD3_A_TEXT_REVEAL            0x009FCB78u
#define DOD3_A_PLAYER_CONTROLLER_VTABLE 0x0173ADA0u /* the player's controller (patches/cheats.cpp) */
#define DOD3_O_PAWN_CONTROLLER        0x1E8u /* APawn::Controller */
#define DOD3_O_CONTROLLER_PAWN        0x1CCu /* AController::Pawn */
#define DOD3_O_SHOOTING_CURSOR      0x13F4u /* ASqex03GamePawn: m_xTarget.m_xShooting.m_vCurPos, (x, y) of the screen */
#define DOD3_O_SHOOTING_RECT        0x1448u /* m_xTarget.m_xShooting.m_fShootingRect_Up, _Bottom, _Left, _Right */
#define DOD3_O_OPTION_CAMERA_FLAGS  0x40u /* USqex03GameOption, as the camera stick reads it (func_0095DA10) */
#define DOD3_O_OPTION_CAMERA_SENS_Y 0x4Cu /* ... the up/down sensitivity, (setting + 1) / 8 (vslot_144) */
#define DOD3_OPTION_INVERT_Y        0x04000000u /* ... in the flags: up/down inverted */
#define DOD3_O_HUD_CANVAS          0x414u /* ASqex03GameHUD: AHUD::Canvas */
#define DOD3_O_HUD_SCREEN_POS       0x748u /* ASqex03GameHUD: CalcTransformPosition's results, a TArray of (x, y) */
#define DOD3_A_TREE_PROXY_VTABLE    0x016E8C34u /* FSpeedTreeSceneProxy */
#else
#define DOD3_EBOOT_NAME                "1.00"
#define DOD3_FN_GC_REACH               func_00EE6538
#define DOD3_FN_GC_REACH_LIFTED        func_00EE6538_lifted
#define DOD3_FN_COLLECT_GARBAGE        func_000C1E50
#define DOD3_FN_COLLECT_GARBAGE_LIFTED func_000C1E50_lifted
#define DOD3_FN_PERIODIC_GC            func_0041C270
#define DOD3_FN_COLLISION_TEST         func_00272F58
#define DOD3_FN_COLLISION_TEST_LIFTED  func_00272F58_lifted
#define DOD3_FN_GET_MAX_TICK_RATE      func_00424460
#define DOD3_FN_APP_REALLOC            func_0001028C
#define DOD3_FN_EXEC_GETSTRING         func_0145D030
#define DOD3_FN_EXEC_BRIDGE            func_013F31B0
#define DOD3_FN_GMALLOC_CREATE         func_008EBDD0
#define DOD3_FN_TARRAY_ADDITEM         func_00ECDD7C
#define DOD3_FN_GC_PREPARE             func_000C1D48
#define DOD3_FN_GC_REACH_A             func_00EE6360
#define DOD3_FN_GC_REACH_B             func_00EE6408
#define DOD3_FN_APP_ERRORF             func_00012538
#define DOD3_A_EXEC_GETSTRING          0x0145D030u
#define DOD3_A_EXEC_BRIDGE             0x013F31B0u
#define DOD3_A_FAST_POLL_LR            0x008B0DD8u
#define DOD3_A_RT_IDLE_POLL_LR         0u /* not mapped: the idle back-off is off */
#define DOD3_A_PERIODIC_GC_RET         0x0041C2C8u
#define DOD3_A_LIMITER_SLEEP_RET       0x008EDF10u
#define DOD3_A_INFLATE_PUSH_LR         0x00AC7568u
#define DOD3_GC_CODE_SHIFT             0u
#define DOD3_A_FPS_NUMERATOR           0x008EDC5Cu
#define DOD3_A_GENGINE                 0x01999164u
#define DOD3_A_RENDER_IDLE_TICK_HZ     0x01991234u /* as 1.01's: the data is laid out alike (checked by its value) */
#define DOD3_A_SHA_TABLE_LO            0x019AD000u
#define DOD3_A_SHA_TABLE_HI            0x019AD480u
#define DOD3_A_GNATIVES                0x019BF370u
#define DOD3_A_GWORLD                  0x0199B880u
#define DOD3_A_GOBJOBJECTS             0x01A0C2B4u
#define DOD3_A_GOBJ_FIRST_GC_INDEX     0x01A0C33Cu
#define DOD3_A_GC_VISIT_COUNTER        0x019C816Cu
#define DOD3_A_PERM_OBJ_START          0x019907CCu
#define DOD3_A_PERM_OBJ_END            0x019907D0u
#define DOD3_A_GMALLOC                 0x0197FFA0u
#define DOD3_A_GERROR                  0x0197FF84u
#define DOD3_A_GC_ERROR_FMT            0x016386CCu
#define DOD3_A_SYSTEM_SETTINGS_DATA    0x01A12E0Cu
#endif

/* A code address inside func_00EE6538 (the GC's reachability pass), written
 * as its 1.00 value. */
#define DOD3_GC_PC(a) ((uint32_t)(a) + DOD3_GC_CODE_SHIFT)

#endif /* DOD3_EBOOT_H */
