//! 首次启动和手动重开的安装向导，共用首页的目录检测和安装入口。

use super::*;

impl AppController {
    pub(super) fn initialize_tutorial_state(&self) {
        let active = !self.app_prefs.tutorial_completed;
        self.ui.set_tutorial_active(active);
        self.ui.set_tutorial_step(if active { 1 } else { 0 });
    }

    pub(super) fn handle_tutorial_begin_clicked(&self) {
        if self.tutorial_is_at(1) && !self.ui.get_busy() {
            self.ui.set_page(0);
            self.ui.set_tutorial_step(2);
        }
    }

    // 只由安装的成功回执调用；不在这里关闭进度弹窗，让玩家确认实际结果。
    pub(super) fn advance_tutorial_after_install_finished(&self) {
        if self.tutorial_is_at(2) {
            self.ui.set_tutorial_step(3);
        }
    }

    pub(super) fn handle_tutorial_closed(&mut self, rooms: bool) {
        if !self.ui.get_tutorial_active() || self.ui.get_busy() || (rooms && !self.tutorial_is_at(3)) {
            return;
        }
        self.ui.set_tutorial_active(false);
        self.ui.set_tutorial_step(0);
        self.ui.set_page(if rooms { 2 } else { 0 });
        // 只保存是否再自动打开向导；中途退出不代表社区组件已安装。
        self.app_prefs.tutorial_completed = true;
        self.save_app_prefs();
    }

    fn tutorial_is_at(&self, step: i32) -> bool {
        self.ui.get_tutorial_active() && self.ui.get_tutorial_step() == step
    }
}
