target_sources_ifdef(CONFIG_ZMK_LED_FEEDBACK_LAYER app PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../warning-runtime/test_hooks.c)
