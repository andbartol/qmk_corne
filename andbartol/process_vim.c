#ifndef VIM_JK_TIMEOUT
#define VIM_JK_TIMEOUT 200
#endif

typedef enum {
  VIM_MODE_OFF = 0,
  VIM_MODE_NORMAL,
  VIM_MODE_INSERT,
} vim_mode_t;

uint16_t vim_accum = 0;
bool vim_delete_flag = false;
bool vim_change_flag = false;

static vim_mode_t vim_mode = VIM_MODE_OFF;
static int vim_layer_index = -1;

static bool vim_jk_pending = false;
static uint16_t vim_jk_timer = 0;

static bool vim_is_escape_keycode(uint16_t keycode) {
#ifdef TAP_DANCE_ENABLE
  if (IS_QK_TAP_DANCE(keycode)) return true;
#endif
  return keycode == KC_ESC;
}

static bool vim_is_modifier_or_layer_key(uint16_t keycode) {
  if (IS_MODIFIER_KEYCODE(keycode)) return true;
  return IS_QK_LAYER_TAP(keycode) || IS_QK_LAYER_MOD(keycode) ||
         IS_QK_TO(keycode) || IS_QK_MOMENTARY(keycode) ||
         IS_QK_TOGGLE_LAYER(keycode) || IS_QK_LAYER_TAP_TOGGLE(keycode);
}

static void vim_reset_state(void) {
  vim_accum = 0;
  vim_delete_flag = false;
  vim_change_flag = false;
  vim_jk_pending = false;
  vim_jk_timer = 0;
}

static void vim_flush_pending_j(void) {
  if (!vim_jk_pending) return;
  vim_jk_pending = false;
  vim_jk_timer = 0;
  tap_code(KC_J);
}

static void vim_enter_normal(int vimlayer) {
  vim_mode = VIM_MODE_NORMAL;
  vim_reset_state();
  layer_move(vimlayer);
}

static void vim_enter_insert(int vimlayer) {
  vim_mode = VIM_MODE_INSERT;
  vim_reset_state();
  layer_off(vimlayer);
}

static void vim_exit_vim(int vimlayer) {
  vim_mode = VIM_MODE_OFF;
  vim_reset_state();
  layer_off(vimlayer);
}

static void vim_finish_delete(int vimlayer) {
  bool was_change = vim_change_flag;
  vim_reset_state();
  if (was_change) {
    vim_enter_insert(vimlayer);
  }
}

static void vim_delete_to_eol(void) {
  SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_LSFT) SS_DOWN(X_END) SS_DELAY(1) SS_UP(X_LCTL) SS_UP(X_LSFT) SS_UP(X_END));
  SEND_STRING(SS_DOWN(X_BSPC) SS_DELAY(1) SS_UP(X_BSPC));
}

static void vim_delete_line(void) {
  SEND_STRING(SS_DOWN(X_HOME) SS_DELAY(1) SS_UP(X_HOME));
  vim_delete_to_eol();
}

static void vim_delete_to_bol(void) {
  SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_LSFT) SS_DOWN(X_HOME) SS_DELAY(1) SS_UP(X_LCTL) SS_UP(X_LSFT) SS_UP(X_HOME));
  SEND_STRING(SS_DOWN(X_BSPC) SS_DELAY(1) SS_UP(X_BSPC));
}

static void vim_send_undo(void) {
  SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_Z) SS_DELAY(1) SS_UP(X_Z) SS_UP(X_LCTL) SS_DELAY(1));
}

static void vim_send_redo(void) {
  SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_LSFT) SS_DOWN(X_Z) SS_DELAY(1) SS_UP(X_LCTL) SS_UP(X_LSFT) SS_UP(X_Z));
}

static bool
vim_process_insert(uint16_t keycode, keyrecord_t *record, int vimlayer) {
  if (!record->event.pressed) {
    if (keycode == KC_J && vim_jk_pending) {
      return false;
    }
    return true;
  }

  bool shift_pressed = (get_mods() & MOD_MASK_SHIFT) != 0;

  if (vim_jk_pending) {
    if (keycode == KC_K && !shift_pressed) {
      // jk: discard the buffered j and return to normal mode
      vim_jk_pending = false;
      vim_jk_timer = 0;
      vim_enter_normal(vimlayer);
      return false;
    }
    // Any other key (including another j): emit the buffered j first, then
    // process this key normally (j will be buffered again below if unshifted).
    vim_flush_pending_j();
  }

  if (vim_is_escape_keycode(keycode)) {
    vim_enter_normal(vimlayer);
    return false;
  }

  if (keycode == KC_J && !shift_pressed) {
    vim_jk_pending = true;
    vim_jk_timer = timer_read();
    return false;
  }

  return true;
}

bool
process_vim_layer(uint16_t keycode, keyrecord_t *record, int vimlayer) {
  vim_layer_index = vimlayer;
  bool is_vim_active = layer_state_is(vimlayer);

  if (is_vim_active && vim_mode != VIM_MODE_NORMAL) {
    vim_mode = VIM_MODE_NORMAL;
    vim_reset_state();
  } else if (!is_vim_active && vim_mode == VIM_MODE_NORMAL) {
    vim_mode = VIM_MODE_OFF;
    vim_reset_state();
  }

  if (vim_mode == VIM_MODE_INSERT) {
    return vim_process_insert(keycode, record, vimlayer);
  }

  if (vim_mode != VIM_MODE_NORMAL) return true;

  if (!record->event.pressed) return true;

  uint8_t mods = get_mods();
  bool shift_pressed = mods & MOD_MASK_SHIFT;
  bool ctrl_pressed  = mods & MOD_MASK_CTRL;

  if (keycode == KC_W) {
    uint16_t times = vim_accum != 0 ? vim_accum : 1;
    bool is_delete = vim_delete_flag;
    if (is_delete) {
      for (; times > 0; times--)
        SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_DEL) SS_DELAY(1) SS_UP(X_LCTL) SS_UP(X_DEL));
    } else {
      for (; times > 0; times--)
        SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_RIGHT) SS_DELAY(1) SS_UP(X_LCTL) SS_UP(X_RIGHT));
    }
    if (is_delete) vim_finish_delete(vimlayer);
    else vim_accum = 0;
    return false;
  }
  else if (keycode == KC_B) {
    uint16_t times = vim_accum != 0 ? vim_accum : 1;
    bool is_delete = vim_delete_flag;
    if (is_delete) {
      for (; times > 0; times--)
        SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_BSPC) SS_DELAY(1) SS_UP(X_LCTL) SS_UP(X_BSPC));
    } else {
      for (; times > 0; times--)
        SEND_STRING(SS_DOWN(X_LCTL) SS_DOWN(X_LEFT) SS_DELAY(1) SS_UP(X_LCTL) SS_UP(X_LEFT));
    }
    if (is_delete) vim_finish_delete(vimlayer);
    else vim_accum = 0;
    return false;
  }
  else if (keycode == KC_D) {
    if (shift_pressed) {
      vim_delete_to_eol();
      vim_finish_delete(vimlayer);
      return false;
    }
    if (vim_delete_flag) {
      uint16_t times = vim_accum != 0 ? vim_accum : 1;
      for (; times > 0; times--) {
        vim_delete_line();
      }
      vim_finish_delete(vimlayer);
    }
    else
      vim_delete_flag = true;
    return false;
  }
  else if (keycode == KC_X) {
    uint16_t times = vim_accum != 0 ? vim_accum : 1;
    for (; times > 0; times--)
      SEND_STRING(SS_DOWN(X_DEL) SS_DELAY(1) SS_UP(X_DEL));
    vim_reset_state();
    return false;
  }
  else if (keycode == KC_C) {
    if (shift_pressed) {
      vim_delete_to_eol();
      vim_change_flag = true;
      vim_finish_delete(vimlayer);
      return false;
    }
    vim_delete_flag = true;
    vim_change_flag = true;
    return false;
  }
  else if (keycode == KC_I) {
    if (shift_pressed)
      SEND_STRING(SS_DOWN(X_HOME) SS_DELAY(1) SS_UP(X_HOME));
    vim_enter_insert(vimlayer);
    return false;
  }
  else if (keycode == KC_A) {
    if (shift_pressed)
      SEND_STRING(SS_DOWN(X_END) SS_DELAY(1) SS_UP(X_END));
    vim_enter_insert(vimlayer);
    return false;
  }
  else if (vim_is_escape_keycode(keycode)) {
    if (ctrl_pressed) {
      vim_send_redo();
      vim_reset_state();
    } else {
      vim_exit_vim(vimlayer);
    }
    return false;
  }
  else if (keycode == KC_HOME) {
    if (vim_delete_flag) {
      vim_delete_to_bol();
      vim_finish_delete(vimlayer);
      return false;
    }
    vim_accum = 0;
    return true;
  }
  else if (keycode == KC_U) {
    vim_send_undo();
    vim_reset_state();
    return false;
  }
  else if (keycode == KC_END) {
    if (vim_delete_flag) {
      vim_delete_to_eol();
      vim_finish_delete(vimlayer);
      return false;
    }
    vim_accum = 0;
    return true;
  }
  else if (keycode >= KC_1 && keycode <= KC_0) {
    if (keycode == KC_0) vim_accum *= 10;
    else vim_accum = (vim_accum * 10) + keycode - KC_1 + 1;
    return false;
  }
  else if (keycode == KC_LEFT || keycode == KC_DOWN ||
           keycode == KC_UP || keycode == KC_RIGHT) {
    uint16_t times = vim_accum != 0 ? vim_accum : 1;
    bool deleted = false;
    switch (keycode) {
      case KC_RIGHT:
        if (vim_delete_flag) {
          for (; times > 0; times--)
            SEND_STRING(SS_DOWN(X_DEL) SS_DELAY(1) SS_UP(X_DEL));
          deleted = true;
        } else {
          for (; times > 0; times--)
            SEND_STRING(SS_DOWN(X_RIGHT) SS_DELAY(1) SS_UP(X_RIGHT));
        }
        break;
      case KC_LEFT:
        if (vim_delete_flag) {
          for (; times > 0; times--)
            SEND_STRING(SS_DOWN(X_BSPC) SS_DELAY(1) SS_UP(X_BSPC));
          deleted = true;
        } else {
          for (; times > 0; times--)
            SEND_STRING(SS_DOWN(X_LEFT) SS_DELAY(1) SS_UP(X_LEFT));
        }
        break;
      case KC_UP:
        for (; times > 0; times--)
          SEND_STRING(SS_DOWN(X_UP) SS_DELAY(1) SS_UP(X_UP));
        break;
      case KC_DOWN:
        for (; times > 0; times--)
          SEND_STRING(SS_DOWN(X_DOWN) SS_DELAY(1) SS_UP(X_DOWN));
        break;
      default:
        break;
    }
    if (deleted) vim_finish_delete(vimlayer);
    else vim_accum = 0;
    return false;
  }

  // Cancel a pending operator/count on unhandled keys (modifiers and layer
  // keys are excluded so holding e.g. Shift or VIMN does not abort commands).
  if (!vim_is_modifier_or_layer_key(keycode)) {
    vim_delete_flag = false;
    vim_change_flag = false;
    vim_accum = 0;
  }
  return true;
}

void housekeeping_task_user(void) {
  if (vim_mode == VIM_MODE_INSERT && vim_jk_pending &&
      timer_elapsed(vim_jk_timer) >= VIM_JK_TIMEOUT) {
    vim_flush_pending_j();
  }

  if (vim_layer_index >= 0 && vim_mode == VIM_MODE_NORMAL &&
      !layer_state_is((uint8_t)vim_layer_index)) {
    vim_mode = VIM_MODE_OFF;
    vim_reset_state();
  }
}
