# A ';' in a doctest name splits the name for ctest: doctest_discover_tests
# then registers a test that runs nothing. Refuse such names at configure time.
file(GLOB_RECURSE coop_test_sources CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
     "${CMAKE_CURRENT_SOURCE_DIR}/*.h")
foreach(source IN LISTS coop_test_sources)
  file(STRINGS "${source}" bad_names REGEX "(TEST_CASE|SUBCASE|SCENARIO|TEST_CASE_FIXTURE)[(]\"[^\"]*;[^\"]*\"")
  if(bad_names)
    message(FATAL_ERROR "A test name in ${source} has a ';' (ctest would run nothing for it): ${bad_names}")
  endif()
endforeach()

add_executable(coop_tests
  main.cpp
  smoke_test.cpp
  protocol/codec_test.cpp
  protocol/fuzz_test.cpp
  protocol/join_password_test.cpp
  protocol/traffic_crypto_test.cpp
  net/clock_test.cpp
  net/client_test.cpp
  net/small_path_test.cpp
  net/encrypt_loopback_test.cpp
  presence/presence_test.cpp
  voice/jitter_test.cpp
  voice/gate_test.cpp
  voice/spatial_test.cpp
  voice/engine_test.cpp
  host/reader_test.cpp
  host/sampler_test.cpp
  host/flags_test.cpp
  host/flag_watcher_test.cpp
  host/game_flags_test.cpp
  host/flag_events_test.cpp
  host/game_items_test.cpp
  host/notify_test.cpp
  host/save_transfer_test.cpp
  host/session_test.cpp
  host/scene_test.cpp
  overlay/overlay_test.cpp
  overlay/map_icons_test.cpp
  lichii/camera_test.cpp
  lichii/settings_test.cpp
  lichii/puppet_test.cpp
  lichii/puppet_config_test.cpp
  lichii/player_input_test.cpp
  lichii/callers_test.cpp
  lichii/fairy_test.cpp
  lichii/local_fairy_test.cpp
  lichii/local_fairy_drawn_test.cpp
  lichii/local_fairy_director_test.cpp
  lichii/local_fairy_flight_test.cpp
  lichii/local_fairy_aim_test.cpp
  lichii/local_fairy_fix2_test.cpp
  lichii/local_fairy_fix3_test.cpp
  lichii/local_mark_point_test.cpp
  lichii/local_fairy_p1z_test.cpp
  lichii/local_navi_hint_test.cpp
  lichii/local_navi_hint_p1_test.cpp
  lichii/rooms_test.cpp
  lichii/objects_test.cpp
  lichii/npc_anim_test.cpp
  lichii/spawn_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_spawn.cpp
  lichii/ride_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_ride.cpp
  lichii/face_own_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_face_own.cpp
  lichii/warp_fx_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_warp_fx.cpp
  lichii/face_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_face.cpp
  lichii/pause_face_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_pause_face.cpp
  lichii/pause_body_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_pause_body.cpp
  lichii/pause_tunic_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_pause_tunic.cpp
  lichii/local_place_card_test.cpp
  lichii/unequip_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_unequip.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_unequip_game.cpp
  lichii/local_gear_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_local_gear.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_local_gear_game.cpp
  lichii/local_piece_shape_test.cpp
  lichii/puppet_made_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_puppet_made.cpp
  lichii/face_send_test.cpp
  lichii/sound_delay_test.cpp
  lichii/ocarina_hold_test.cpp
  lichii/local_lens_test.cpp
  lichii/ocarina_bind_test.cpp
  lichii/projectiles_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_projectiles.cpp
  lichii/enemy_shots_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_enemy_shots.cpp
  lichii/drops_test.cpp
  lichii/guard_test.cpp
  lichii/snap_test.cpp
  lichii/local_piece_pose_test.cpp
  lichii/scrub_talk_test.cpp
  lichii/chests_test.cpp
  lichii/colors_test.cpp
  lichii/dungeon_test.cpp
  lichii/platforms_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_platforms.cpp
  lichii/counters_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_counters.cpp
  lichii/local_voidout_test.cpp
  lichii/actor_events_test.cpp
  lichii/quest_test.cpp
  lichii/story_test.cpp
  lichii/quests_test.cpp
  lichii/local_hud_full_test.cpp
  lichii/local_hud_full_stack_test.cpp
  lichii/pose_test.cpp
  lichii/local_test.cpp
  lichii/local_game_test.cpp
  lichii/local_view_test.cpp
  lichii/local_hud_test.cpp
  lichii/local_hud_anchor_test.cpp
  lichii/local_minimap_scale_test.cpp   # (RC3.0.1, B118)
  lichii/local_dpad_badge_test.cpp      # (RC3.0.1, B117)
  lichii/local_heart_look_test.cpp
  lichii/local_guides_test.cpp
  lichii/local_guide_sets_test.cpp      # (rc2hud-10-a, B037/B084)
  lichii/local_docommand_test.cpp
  lichii/local_route_test.cpp
  lichii/local_route_latch_test.cpp     # (rc2hud-10-d, B038/B040)
  lichii/local_dungeon_map_test.cpp     # (rc2-b023, B023)
  lichii/local_magic_test.cpp           # (RC3.0.3: shared magic, heart pieces 1-3, talker A-priority)
  lichii/local_hook_detect_test.cpp     # (RC3.0.3: B110 module-only Hookshot detect)
  lichii/local_armor_sync_test.cpp      # (RC3.0.3: B091 Boots + Tunics + Masks + Link-P2 sync)
  lichii/local_tandem_test.cpp          # (RC3.0.3: tandem co-op horseback riding + driver swap)
  lichii/local_streaming_test.cpp       # (RC3.0.3: B120 multi-anchor PVS + AreaCulling guard + floor rescue)
  lichii/local_minigame_test.cpp        # (RC3.0.3: P2 single-actor minigame handoff)
  lichii/local_shot_aim_test.cpp        # (RC3.0.3: P2 Bow/Slingshot aim, nocked arrow carry, Hookshot Sight_Line)
  lichii/local_attention_test.cpp       # (RC3.0.3: parallel read-only AttentionSystem for P2 Z-targeting)
  lichii/local_mirror_test.cpp
  lichii/local_quickswap_test.cpp
  lichii/local_qs_strip_test.cpp
  lichii/local_qs_padswap_test.cpp
  lichii/local_qs_join_test.cpp
  lichii/local_ocarina_p2_test.cpp
  lichii/local_hotkey_p2_test.cpp
  lichii/local_held_test.cpp
  lichii/local_hook_draw_test.cpp
  lichii/local_hook_aim_test.cpp
  lichii/local_p1cam_test.cpp
  lichii/local_cam2_pull_test.cpp
  lichii/local_cam2_see_test.cpp
  lichii/local_cam2_start_test.cpp
  lichii/local_cam2_tight_test.cpp
  lichii/local_view_restore_test.cpp
  lichii/local_bodyframe_test.cpp
  lichii/local_campause_test.cpp
  lichii/local_cullfix_test.cpp
  lichii/local_moments_test.cpp
  lichii/local_down_guard_test.cpp
  lichii/local_qs_shade_test.cpp
  lichii/local_title_test.cpp
  lichii/local_title_game_test.cpp
  lichii/local_hearts_test.cpp
  lichii/local_hearts_fx_test.cpp
  lichii/local_spawn_test.cpp
  lichii/local_signals_test.cpp
  lichii/local_qs_nopause_test.cpp
  lichii/local_viewmgr_test.cpp
  lichii/local_slot_same_test.cpp
  lichii/local_zvig_test.cpp
  lichii/local_automatic_test.cpp
  lichii/local_camfeed_test.cpp
  lichii/local_native_test.cpp
  lichii/local_screen_options_test.cpp
  lichii/local_notice_fit_test.cpp
  lichii/local_hud2_test.cpp
  lichii/local_pickup_test.cpp
  lichii/local_dpad_ud_test.cpp
  lichii/local_map_marks_test.cpp
  lichii/local_map_icons_test.cpp
  lichii/local_p1map_probe_test.cpp   # (rc2-b022)
  lichii/local_item_slot_test.cpp
  lichii/local_agony_test.cpp
  lichii/local_p1_dpad_test.cpp
  lichii/local_view_core_test.cpp
  lichii/local_viewtag_test.cpp
  lichii/local_viewtag_drawn_test.cpp
  lichii/local_pointer_test.cpp
  lichii/smooth_route_test.cpp
  lichii/local_hud_nob_test.cpp
  lichii/world_test.cpp
  lichii/ocarina_test.cpp
  lichii/ocarina_sound_test.cpp
  lichii/look_share_test.cpp
  lichii/local_drink_half_test.cpp
  lichii/local_hand_lock_test.cpp
  lichii/link_sound_test.cpp
  lichii/pickups_test.cpp
  lichii/testinput_test.cpp
  lichii/time_test.cpp
  lichii/local_aim_test.cpp
  lichii/local_aim_p1p2_test.cpp   # (rc2r1-aim-p1p2)
  lichii/local_boomerang_test.cpp
  lichii/every_test.cpp
  lichii/hud_test.cpp
  lichii/game_build_test.cpp
  lichii/game_scan_test.cpp
  lichii/local_ocarina_self_test.cpp
  lichii/boss_test.cpp
  lichii/boss_native_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_boss_native.cpp
  lichii/boss_scenes_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_boss_scenes.cpp
  lichii/teleport_test.cpp
  lichii/local_ocarina_half_test.cpp
  lichii/pvp_test.cpp
  lichii/dbno_test.cpp
  lichii/local_talk_half_test.cpp
  lichii/difficulty_test.cpp
  lichii/live_events_test.cpp
  lichii/shared_scenes_test.cpp
  lichii/scrubs_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_scrubs.cpp
  lichii/local_lockon_test.cpp
  lichii/local_edge_rescue_test.cpp
  lichii/cheat_items_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_cheat_items.cpp
  # These hook files have no emulator code, so they are tested on their own.
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_boss.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_callers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_camera.cpp
  lichii/local_prehide_test.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_drops.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_chests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_colors.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_dungeon.cpp
  lichii/local_dungeon_hud_test.cpp   # (rc2hud-8; own anchor, review B2)
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_quest.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_story.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_quests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_live_events.cpp
  lichii/local_map_floor_test.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_live_places.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_local_game.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_local_net.cpp
  lichii/local_saria_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_local_saria.cpp
  lichii/local_pause_saria_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_local_pause_saria.cpp
  lichii/local_ocarina_p2_show_test.cpp
  lichii/saria_outfit_test.cpp
  lichii/saria_gear_strip_test.cpp
  lichii/saria_mask_bone_face_test.cpp
  lichii/saria_mask_test.cpp
  lichii/unequip_block_test.cpp
  lichii/unequip_pad_test.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_shared_scenes.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_fairy.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_rooms.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_objects_sync.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_npc_anim.cpp
  lichii/local_leave_test.cpp
  lichii/local_leave_game_test.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_pose.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_puppet.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_puppet_config.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_settings.cpp
  lichii/local_mp_bar_test.cpp   # (rc2hud-25)
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_world.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_ocarina.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_ocarina_sound.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_look_share.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_voice.cpp
  lichii/voice_test.cpp
  lichii/local_hud_say_test.cpp
  lichii/test_give_now_test.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_puppet_sound.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_link_sound.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_pickups.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_testinput.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_teleport.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_pvp.cpp
  lichii/local_qs_settle_test.cpp
  lichii/lobby_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_lobby.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_dbno.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_difficulty.cpp
  lichii/mod_share_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_mod_share.cpp
  lichii/local_shot_probe_test.cpp   # (rc2-auto-24)
  ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook/coop_time_sync.cpp
)
target_include_directories(coop_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../lichii/hook)
# The Hookshot module and our patch to Hookshot (hookshot/): what can be checked without the game.
target_sources(coop_tests PRIVATE hookshot/module_test.cpp hookshot/draw_test.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_draw.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_dbno_draw.cpp
  hookshot/chatbox_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_chatbox.cpp
  hookshot/cheats_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_cheats_panel.cpp
  hookshot/png_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_png.cpp
  hookshot/stall_watch_test.cpp
  hookshot/picture_pool_test.cpp   # (rc2r1-minimap-pool)
  hookshot/title_menu_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_title_menu.cpp
  hookshot/pause_menu_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_pause_menu.cpp
  hookshot/saria_outfit_row_test.cpp
  lichii/local_join_test.cpp
  hookshot/longshot_settings_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_longshot_settings.cpp
  hookshot/host_menu_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_host_menu.cpp
  hookshot/input_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_input.cpp
  hookshot/mods_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_mod_json.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_mod_library.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_mods.cpp
  hookshot/mod_plugins_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_mod_plugins.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_mod_guard.cpp
  hookshot/rando_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_rando.cpp
  hookshot/mods_tab_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_mods_tab.cpp
  hookshot/look_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_look.cpp
  hookshot/look_paint_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_look_paint.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_look_parts.cpp
  hookshot/look_menu_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_look_menu.cpp
  hookshot/charselect_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_charselect.cpp
  hookshot/save_root_test.cpp   # (RC3.0.1, B119: coop_save_root.h's rules, header only)
  hookshot/png_alpha_test.cpp   # (RC3.0.1, B117 audit: alpha kept from the pack to the overlay's RGBA)
  hookshot/look_view_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_look_view.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_look_tunic.cpp
  hookshot/texture_override_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_texture.c
  hookshot/lobby_tab_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_lobby_tab.cpp
  hookshot/i18n_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_i18n.cpp)
target_include_directories(coop_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src)
if(NOT WIN32)   # the module's Linux clipboard (wl-copy, xclip, xsel), tried with stand-in tools
  target_sources(coop_tests PRIVATE hookshot/clipboard_posix_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src/coop_clipboard_posix.cpp)
endif()
target_link_libraries(coop_tests PRIVATE coop coop_presence coop_host coop_overlay coop_voice monocypher doctest::doctest coop_warnings)
# The session tests run the real server in process.
target_link_libraries(coop_tests PRIVATE coop_server_lib)
doctest_discover_tests(coop_tests)

add_subdirectory(server)

# The test tool runs a server and two clients for 3 s and loses nothing.
add_test(NAME coop_test_two_clients COMMAND coop_test --clients 2 --seconds 3 --port 0 --report-every 0)

# Where the test data files are (source paths are trimmed out of __FILE__, cmake/trim_paths.cmake).
target_compile_definitions(coop_tests PRIVATE COOP_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# The sample code mod (hookshot/samples/hello-mod), loaded through the real loader by mod_plugins_test.cpp.
add_library(coop_sample_mod MODULE ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/samples/hello-mod/hello_mod.c)
target_include_directories(coop_sample_mod PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/src)
set_target_properties(coop_sample_mod PROPERTIES PREFIX "" OUTPUT_NAME hello_mod C_VISIBILITY_PRESET hidden)
add_dependencies(coop_tests coop_sample_mod)
target_compile_definitions(coop_tests PRIVATE COOP_SAMPLE_MOD="$<TARGET_FILE:coop_sample_mod>"
  COOP_SAMPLE_MOD_JSON="${CMAKE_CURRENT_SOURCE_DIR}/../hookshot/samples/hello-mod/mod.json")
