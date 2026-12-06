use super::*;
use anyhow::{Context, ensure};
use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType};
use slint::platform::{Platform, PointerEventButton, WindowAdapter, WindowEvent};

struct Offscreen(Rc<MinimalSoftwareWindow>);
impl Platform for Offscreen {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, slint::PlatformError> {
        Ok(self.0.clone())
    }
}

fn click(window: &MinimalSoftwareWindow, x: f32, y: f32) {
    let position = slint::LogicalPosition::new(x, y);
    let button = PointerEventButton::Left;
    window.dispatch_event(WindowEvent::PointerPressed { position, button });
    window.dispatch_event(WindowEvent::PointerReleased { position, button });
}
fn frame(
    w: &MinimalSoftwareWindow,
    width: u32,
    height: u32,
) -> slint::SharedPixelBuffer<slint::Rgb8Pixel> {
    w.set_size(slint::PhysicalSize::new(width, height));
    slint::platform::update_timers_and_animations();
    w.request_redraw();
    let mut pixels = slint::SharedPixelBuffer::new(width, height);
    assert!(w.draw_if_needed(|r| {
        r.render(pixels.make_mut_slice(), width as usize);
    }));
    pixels
}

fn seed(ui: &AppWindow) {
    ui.set_is_admin(false);
    ui.set_has_target(true);
    ui.set_target_text(
        r"C:\BrtWork\SteamLibrary\steamapps\common\Boundary\ProjectBoundary\Binaries\Win64".into(),
    );
    ui.set_vnt_username("Guest-07".into());
    ui.set_vnt_network_code("ORB-19".into());
    ui.set_vnt_server_text("127.0.0.1:11010".into());
    ui.set_vnt_game_port("18777".into());
    ui.set_fixed_room_port("18777".into());
    ui.set_server_rows(ModelRc::new(VecModel::from(vec![ServerRow {
        name: "BRT Test Room".into(),
        address: "192.0.2.8:18777".into(),
        meta: "TDM".into(),
        players: "2 / 10".into(),
        state: "UDP".into(),
        active: true,
        joinable: true,
    }])));
    ui.set_port_rows(ModelRc::new(VecModel::from(vec![PortRow {
        label: "UDP / 18777".into(),
        detail: "Boundary / PID 200".into(),
        protocol: "UDP".into(),
        port: 18777,
        pid: 200,
        occupied: true,
        expected: false,
    }])));
}
fn nav(window: &MinimalSoftwareWindow, width: u32, tab: usize) {
    click(
        window,
        18. + (width as f32 - 36.) * (tab as f32 + 0.5) / 4.,
        60.,
    );
}

fn online_tab(window: &MinimalSoftwareWindow, width: u32, network: bool) {
    let left = if width < 776 { 32. } else { 40. };
    click(window, left + if network { 142. } else { 47. }, if width < 776 { 132. } else { 140. });
}

fn type_text(w: &MinimalSoftwareWindow, value: &str) {
    for ch in value.chars() {
        let text: SharedString = ch.to_string().into();
        w.dispatch_event(WindowEvent::KeyPressed { text: text.clone() });
        w.dispatch_event(WindowEvent::KeyReleased { text });
    }
}


#[test]
fn workbench_controller_standard_user_can_inspect_p2p() -> Result<()> {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(Offscreen(window.clone())))?;
    let ui = AppWindow::new()?;
    let controller = AppController::new(ui.clone_strong())?;
    controller
        .borrow()
        .stop_background
        .store(true, Ordering::Relaxed);
    controller.borrow_mut().is_admin = false;
    ui.set_is_admin(false);
    AppController::bind_callbacks(&controller);
    ui.show()?;
    frame(&window, 640, 480);
    ui.set_servers_loading(true);
    nav(&window, 640, 1);
    frame(&window, 640, 480);
    assert_eq!(controller.borrow().active_page.load(Ordering::Relaxed), 2);
    online_tab(&window, 640, true);
    frame(&window, 640, 480);
    assert_eq!(ui.get_page(), 3);
    assert_eq!(controller.borrow().active_page.load(Ordering::Relaxed), 3);
    nav(&window, 640, 0);
    frame(&window, 640, 480);
    ui.set_vnt_status_text("stale status".into());
    nav(&window, 640, 1);
    frame(&window, 640, 480);
    assert_eq!(ui.get_page(), 3);
    assert_ne!(ui.get_vnt_status_text(), "stale status");
    ui.set_vnt_status_text("stale status".into());
    ui.invoke_vnt_refresh_clicked();
    assert_ne!(ui.get_vnt_status_text(), "stale status");
    assert!(!ui.get_show_app_dialog());
    ui.invoke_vnt_start_clicked();
    assert!(ui.get_app_dialog_error() && ui.get_show_app_dialog());
    assert!(controller.borrow().vnt_session.is_none());
    ui.hide()?;
    Ok(())
}

#[test]
fn workbench_actions_as_standard_user() -> Result<()> {
    let w = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(Offscreen(w.clone())))?;
    let ui = AppWindow::new()?;
    seed(&ui);
    ui.set_language(1);
    ui.show()?;
    let events = Rc::new(RefCell::new(Vec::new()));
    macro_rules! on_action {
        ($callback:ident, $name:literal) => {{
            let events = events.clone();
            ui.$callback(move || events.borrow_mut().push($name.to_string()));
        }};
    }
    on_action!(on_refresh_servers_clicked, "refresh-list");
    on_action!(on_vnt_refresh_clicked, "refresh-network");
    on_action!(on_vnt_start_clicked, "start-network");
    on_action!(on_detect_processes_clicked, "processes");
    on_action!(on_stop_processes_clicked, "stop-related");
    on_action!(on_check_updates_clicked, "updates");
    on_action!(on_open_logs_clicked, "logs");
    on_action!(on_open_github_proxy_dialog_clicked, "select-proxy");
    on_action!(on_refresh_github_proxies_clicked, "refresh-proxy");
    let joined = events.clone();
    ui.on_join_server_clicked(move |ip| joined.borrow_mut().push(format!("join {ip}")));
    let copied = events.clone();
    ui.on_copy_server_address_clicked(move |ip| copied.borrow_mut().push(format!("copy {ip}")));
    let stopped = events.clone();
    ui.on_stop_port_process_clicked(move |proto, port, pid| {
        stopped.borrow_mut().push(format!("{proto}/{port}/{pid}"))
    });
    let weak = ui.as_weak();
    let clipboard = events.clone();
    ui.on_copy_feedback_clicked(move || {
        servers::copy_feedback(&weak.unwrap(), |number| {
            clipboard.borrow_mut().push(number.to_owned());
            Ok(())
        })
        .unwrap();
    });

    frame(&w, 640, 480);
    nav(&w, 640, 1);
    assert_eq!(ui.get_page(), 2);
    assert!(ui.get_fixed_room_pve());
    for (scale, width, height) in [(1.0, 640, 480), (1.5, 960, 720)] {
        w.dispatch_event(WindowEvent::ScaleFactorChanged { scale_factor: scale });
        frame(&w, width, height);
        assert_eq!(ui.window().scale_factor(), scale);
        for pve in [true, false] {
            let center = ui.invoke_room_mode_center(pve);
            click(&w, center.x, center.y);
            assert_eq!(ui.get_fixed_room_pve(), pve,
                "Room mode click at ({}, {}), scale {scale}", center.x, center.y);
        }
    }
    w.dispatch_event(WindowEvent::ScaleFactorChanged { scale_factor: 1.0 });
    frame(&w, 640, 480);
    let center = ui.invoke_room_mode_center(true);
    click(&w, center.x, center.y);
    online_tab(&w, 640, true);
    frame(&w, 640, 480);
    click(&w, 530., 132.);
    // The network page routes both account types back to Rooms for verified invites.
    for admin in [false, true] {
        ui.set_is_admin(admin);
        let rendered = frame(&w, 640, 480);
        let rooms_y = (280..470).find(|&y| {
            rendered.as_slice()[y * 640 + 50] == slint::Rgb8Pixel::new(0x7b, 0xdb, 0xba)
        }).expect("Open Rooms must be visible") as f32 + 12.;
        click(&w, 105., rooms_y);
        assert_eq!(ui.get_page(), 2, "Open Rooms as admin={admin}");
        assert_eq!(*events.borrow(), ["refresh-network"]);
        frame(&w, 640, 480);
        online_tab(&w, 640, true);
        frame(&w, 640, 480);
        assert_eq!(ui.get_page(), 3);
    }
    nav(&w, 640, 3);
    frame(&w, 640, 480);
    click(&w, 548., 265.);
    assert!(ui.get_feedback_copied());
    assert_eq!(events.borrow().last().unwrap(), "1048069240");
    assert!(servers::copy_feedback(&ui, |_| anyhow::bail!("clipboard busy")).is_err());
    assert!(!ui.get_feedback_copied());
    frame(&w, 1260, 780);
    click(&w, 105., 390.);
    click(&w, 250., 390.);
    click(&w, 100., 522.);
    click(&w, 210., 522.);

    nav(&w, 1260, 2);
    frame(&w, 1260, 780);
    click(&w, 100., 328.);
    click(&w, 255., 328.);
    click(&w, 1150., 425.);

    nav(&w, 1260, 1);
    frame(&w, 1260, 780);
    online_tab(&w, 1260, false);
    frame(&w, 1260, 780);
    assert!(ui.get_fixed_room_pve());
    assert_eq!(ui.get_fixed_room_port(), "18777");
    assert_eq!(ui.get_vnt_network_code(), "ORB-19");
    click(&w, 180., 214.);
    type_text(&w, "192.0.2.9:18777");
    click(&w, 1160., 215.);
    // 公开目录插在社区服列表前；以首个实际绘制的在线标记找到该行，不再点旧布局坐标。
    let rendered=frame(&w,1260,780);
    let marker=(400..750).find(|y|(10..80).any(|x|{
        let at=(y*1260+x)*3;rendered.as_bytes()[at..at+3]==[0x81,0xd8,0xb0]
    })).expect("Community server online marker must be visible") as f32;
    let row_y=marker+18.;
    // 状态栏与首行属于同一个区块；刷新按钮紧邻该状态栏上方。
    let refresh_bottom = (400..marker as usize).rev().find(|&y| {
        rendered.as_slice()[y * 1260 + 1208] == slint::Rgb8Pixel::new(0x24, 0x2d, 0x2c)
    }).expect("Community list refresh control must be visible");
    click(&w, 1208., refresh_bottom as f32 - 10.);
    click(&w,1120.,row_y);
    click(&w,1195.,row_y);
    assert_eq!(
        &events.borrow()[2..],
        [
            "updates",
            "logs",
            "select-proxy",
            "refresh-proxy",
            "processes",
            "stop-related",
            "UDP/18777/200",
            "join 192.0.2.9:18777",
            "refresh-list",
            "join 192.0.2.8:18777",
            "copy 192.0.2.8:18777",
        ]
    );
    ui.hide()?;
    Ok(())
}

#[test]
fn tailscale_room_buttons_dispatch_from_the_rooms_page() -> Result<()> {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(Offscreen(window.clone())))?;
    let ui = AppWindow::new()?;
    seed(&ui);
    ui.set_language(1);
    let actions = Rc::new(RefCell::new(Vec::new()));
    let host = actions.clone();
    ui.on_tailscale_room_clicked(move || host.borrow_mut().push("host-or-copy".to_owned()));
    let guest = actions.clone();
    ui.on_join_clipboard_clicked(move || guest.borrow_mut().push("paste".to_owned()));
    let joined = actions.clone();
    ui.on_join_server_clicked(move |address| joined.borrow_mut().push(address.to_string()));
    ui.show()?;
    frame(&window, 1260, 780);
    nav(&window, 1260, 1);
    assert_eq!(ui.get_page(), 2);
    for running in [false, true] {
        ui.set_fixed_room_running(running);
        let view = frame(&window, 1260, 780);
        let row = ui.invoke_room_action_center(true).y as usize;
        // Both Tailscale actions are the first highlighted button on their respective row.
        let start = if running { row + 18 } else { row - 18 };
        let y = (start..start + 85).find(|&y|
            view.as_slice()[y * 1260 + 50] == slint::Rgb8Pixel::new(0xff, 0xbd, 0x70)
        ).expect("Tailscale action must be visible on the room page") + 10;
        click(&window, 58., y as f32);
        assert_eq!(actions.borrow().as_slice(), ["host-or-copy"]);
        actions.borrow_mut().clear();
    }
    ui.set_fixed_room_running(false);
    frame(&window, 1260, 780);
    click(&window, 1160., 215.);
    assert_eq!(actions.borrow().as_slice(), ["paste"]);
    click(&window, 180., 214.);
    type_text(&window, "100.64.0.5:18777");
    click(&window, 1160., 215.);
    assert_eq!(actions.borrow().as_slice(), ["paste", "100.64.0.5:18777"]);
    ui.hide()?;
    Ok(())
}
#[test]
fn offline_no_tun_preference_allows_local_pve_lobby_preflight() -> Result<()> {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(Offscreen(window.clone())))?;
    let ui = AppWindow::new()?;
    let controller = AppController::new(ui.clone_strong())?;
    controller.borrow().stop_background.store(true, Ordering::Relaxed);
    AppController::bind_callbacks(&controller);

    // 故意选择缺失的目录，让真实启动回调在目录预检处结束。
    let missing = std::env::temp_dir().join(format!("brt-missing-{}", uuid::Uuid::new_v4()));
    let expected = controller.borrow().core.normalize_selected_path(&missing).unwrap_err().to_string();
    controller.borrow_mut().set_current_target(Some(missing), "");
    ui.set_launch_pve_server(true);
    ui.set_vnt_no_tun(true);
    assert!(!ui.get_vnt_running());
    ui.show()?;
    let rendered = frame(&window, 640, 480);
    assert!(!ui.get_show_app_dialog());
    // 用主按钮的橙色填充定位，首页提示的高度可随语言或窗口宽度变化。
    let y = (180..465).find(|&y| {
        rendered.as_slice()[y * 640 + 100] == slint::Rgb8Pixel::new(0xff, 0xb7, 0x65)
    }).expect("launch lobby action must be visible");
    click(&window, 135., y as f32 + 15.);
    assert!(ui.get_show_app_dialog() && ui.get_app_dialog_error());
    assert_eq!(ui.get_app_dialog_text().as_str(), expected);
    ui.hide()?;
    Ok(())
}

fn click_guide(ui: &AppWindow, w: &MinimalSoftwareWindow, action: i32) {
    let center = ui.invoke_tutorial_action_center(action);
    click(w, center.x, center.y);
}

#[test]
fn setup_guide_standard_user_can_select_a_folder_and_retry_without_false_success() -> Result<()> {
    let w = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(Offscreen(w.clone())))?;
    let ui = AppWindow::new()?;
    let controller = AppController::new(ui.clone_strong())?;
    let home = std::env::temp_dir().join(format!("brt-wizard-ui-{}", uuid::Uuid::new_v4()));
    {
        let mut c = controller.borrow_mut();
        c.stop_background.store(true, Ordering::Relaxed);
        Arc::make_mut(&mut c.core).installer_home = home.clone();
        c.is_admin = false;
        c.app_prefs.tutorial_completed = false;
        c.initialize_tutorial_state();
    }
    ui.set_is_admin(false);
    AppController::bind_callbacks(&controller);
    let installs = Rc::new(std::cell::Cell::new(0u32));
    let detects = Rc::new(std::cell::Cell::new(0u32));
    // 本用例只验证按钮路由；下方随包用例使用未替换的安装回调及真实文件。
    let seen = Rc::clone(&installs);
    ui.on_install_clicked(move || seen.set(seen.get() + 1));
    let seen = Rc::clone(&detects);
    ui.on_redetect_clicked(move || seen.set(seen.get() + 1));
    let weak = ui.as_weak();
    ui.on_copy_feedback_clicked(move || {
        servers::copy_feedback(&weak.unwrap(), |value| {
            ensure!(value == "1048069240");
            Ok(())
        }).unwrap();
    });

    ui.show()?;
    for (language, width, height) in [(0, 640, 480), (1, 980, 600), (2, 640, 480)] {
        ui.set_language(language);
        ui.set_has_target(false);
        assert!(ui.get_tutorial_active() && ui.get_tutorial_step() == 1);
        frame(&w, width, height);
        click_guide(&ui, &w, 4);
        assert!(ui.get_feedback_copied());
        click_guide(&ui, &w, 0);
        assert_eq!(ui.get_tutorial_step(), 2);
        frame(&w, width, height);
        let previous = installs.get();
        click_guide(&ui, &w, 0);
        assert_eq!(installs.get(), previous, "a game folder is required");
        click_guide(&ui, &w, 3);
        assert_eq!(detects.get(), previous + 1);
        click_guide(&ui, &w, 2);
        assert!(ui.get_show_app_dialog() && ui.get_app_dialog_input());
        ui.set_app_dialog_input_text("".into());
        ui.invoke_app_dialog_primary();
        assert!(ui.get_show_app_dialog() && !ui.get_has_target());
        ui.invoke_app_dialog_secondary();
        assert!(!ui.get_show_app_dialog() && ui.get_tutorial_step() == 2);

        ui.set_has_target(true);
        frame(&w, width, height);
        click_guide(&ui, &w, 0);
        assert_eq!(installs.get(), previous + 1, "no blanket admin requirement");
        assert_eq!(ui.get_tutorial_step(), 2, "clicking is not completing");
        click_guide(&ui, &w, 1);
        assert!(!ui.get_tutorial_active() && ui.get_tutorial_step() == 0);
        assert_eq!(ui.get_page(), 0);
        if language == 0 {
            // 已退出的玩家仍可在首页真实点击「安装向导」重新打开。
            frame(&w, width, height);
            click(&w, 573., 429.);
            assert_eq!(ui.get_tutorial_step(), 1);
        } else if language != 2 {
            ui.set_tutorial_active(true);
            ui.set_tutorial_step(1);
        }
    }
    ui.hide()?;
    fs::remove_dir_all(home)?;
    Ok(())
}

#[test]
fn workbench_snapshots_and_navigation() -> Result<()> {
    let w = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(Offscreen(w.clone())))?;
    let ui = AppWindow::new()?;
    seed(&ui);
    ui.show()?;
    let output = std::env::var_os("BOUNDARY_UI_CAPTURE").map(PathBuf::from);
    if let Some(path) = &output {
        fs::create_dir_all(path)?;
    }
    let pages = [
        (0, 0, "play"),
        (1, 2, "rooms"),
        (1, 3, "network"),
        (2, 1, "diagnostics"),
        (3, 4, "settings"),
    ];
    for (width, height) in [(1260, 780), (640, 480)] {
        let mut signatures = std::collections::HashSet::new();
        for (lang, suffix) in [(0, "zh"), (1, "en"), (2, "ja")] {
            ui.set_language(lang);
            ui.set_language_mode(lang);
            frame(&w, width, height);
            for (tab, page, name) in pages {
                nav(&w, width, tab);
                if tab == 1 {
                    frame(&w, width, height);
                    online_tab(&w, width, page == 3);
                }
                ensure!(
                    ui.get_page() == page,
                    "Navigation failed: {name}, {width}, {suffix}"
                );
                let pixels = frame(&w, width, height);
                let bytes = pixels.as_bytes();
                let body = &bytes[(width as usize * 104 + 18) * 3..];
                let bright = body
                    .chunks_exact(3)
                    .filter(|p| p[0] > 120 && p[1] > 120 && p[2] > 120)
                    .count();
                ensure!(
                    bright > 1000,
                    "Page body is blank: {name}, {width}, {suffix}"
                );
                ensure!(
                    signatures.insert(crc32fast::hash(body)),
                    "Duplicate page or translation: {name}, {suffix}"
                );
                if let Some(dir) = &output {
                    image::save_buffer(
                        dir.join(format!("{name}-{suffix}-{width}.png")),
                        bytes,
                        width,
                        height,
                        image::ColorType::Rgb8,
                    )?;
                }
            }
        }
        if let Some(dir) = &output {
            ui.set_language(0);
            ui.set_language_mode(0);
            ui.set_page(0);
            ui.set_tutorial_step(1);
            ui.set_tutorial_active(true);
            let pixels = frame(&w, width, height);
            image::save_buffer(dir.join(format!("setup-zh-{width}.png")), pixels.as_bytes(), width, height, image::ColorType::Rgb8)?;
            for step in [2, 3] {
                ui.set_tutorial_step(step);
                let pixels = frame(&w, width, height);
                image::save_buffer(dir.join(format!("setup-step{step}-zh-{width}.png")), pixels.as_bytes(), width, height, image::ColorType::Rgb8)?;
            }
            ui.set_tutorial_active(false);
        }
    }
    ui.hide()?;
    Ok(())
}


#[test]
#[ignore = "requires the extracted player package and a copy of the retail EXE"]
fn offscreen_payload_switch_requires_explicit_confirmation() -> Result<()> {
    let bundle = PathBuf::from(std::env::var_os("BOUNDARY_QA_BUNDLE_DIR")
        .ok_or_else(|| anyhow::anyhow!("Missing BOUNDARY_QA_BUNDLE_DIR"))?);
    let retail = PathBuf::from(std::env::var_os("BOUNDARY_QA_WIN64")
        .ok_or_else(|| anyhow::anyhow!("Missing BOUNDARY_QA_WIN64"))?);
    run_offscreen_install(bundle, retail, false)
}

#[test]
#[ignore = "requires the extracted player package and a copy of the retail EXE"]
fn offscreen_wizard_installs_real_bundle_after_recoverable_failure() -> Result<()> {
    let bundle = PathBuf::from(std::env::var_os("BOUNDARY_QA_BUNDLE_DIR").context("Missing BOUNDARY_QA_BUNDLE_DIR")?);
    let retail = PathBuf::from(std::env::var_os("BOUNDARY_QA_WIN64").context("Missing BOUNDARY_QA_WIN64")?);
    run_offscreen_install(bundle, retail, true)
}

fn run_offscreen_install(bundle: PathBuf, retail: PathBuf, wizard: bool) -> Result<()> {
    let root = std::env::temp_dir().join(format!("brt-switch-ui-{}", uuid::Uuid::new_v4()));
    let target = root.join("ProjectBoundary/Binaries/Win64");
    fs::create_dir_all(&target)?;
    fs::copy(retail.join(core::GAME_EXE), target.join(core::GAME_EXE))?;
    let payload = target.join("Payload.dll");
    // 向导失败/取消用干净目标；未知 DLL 会在解包之前优先弹出确认框。
    if !wizard { fs::write(&payload, b"QA unknown component")?; }

    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(Offscreen(window.clone())))?;
    let ui = AppWindow::new()?;
    let controller = AppController::new(ui.clone_strong())?;
    let session_logs = controller.borrow().core.installer_home.join("logs");
    {
        let mut c = controller.borrow_mut();
        c.stop_background.store(true, Ordering::Relaxed);
        let installer = Arc::make_mut(&mut c.core);
        installer.runtime_dir = bundle.clone();
        installer.installer_home = root.join("profile");
        c.app_prefs.language = i18n::LANGUAGE_ZH;
        c.sync_slint_language(i18n::LANGUAGE_ZH);
        if wizard {
            c.is_admin = false;
            c.app_prefs.tutorial_completed = false;
            c.initialize_tutorial_state();
            ui.set_is_admin(false);
        } else {
            c.set_current_target(Some(target.clone()), "QA");
        }
    }
    AppController::bind_callbacks(&controller);
    ui.show()?;
    let install = || {
        if wizard {
            frame(&window, 640, 480);
            click_guide(&ui, &window, 0);
        } else {
            ui.invoke_install_clicked();
        }
    };
    let wait = || {
        let deadline = std::time::Instant::now() + Duration::from_secs(90);
        while ui.get_busy() {
            assert!(std::time::Instant::now() < deadline, "Install worker timed out");
            controller.borrow_mut().drain_messages();
            thread::sleep(Duration::from_millis(10));
        }
    };
    if wizard {
        // 不是预先注入目标；从向导实际点击并提交游戏根目录，与玩家路径相同。
        frame(&window, 640, 480);
        click_guide(&ui, &window, 0);
        assert_eq!(ui.get_tutorial_step(), 2);
        frame(&window, 640, 480);
        click_guide(&ui, &window, 2);
        assert!(ui.get_show_app_dialog() && ui.get_app_dialog_input());
        ui.set_app_dialog_input_text(root.to_string_lossy().as_ref().into());
        ui.invoke_app_dialog_primary();
        assert!(ui.get_has_target() && !ui.get_show_app_dialog(), "{}", ui.get_app_dialog_text());
        let block = root.join("profile").join("install");
        fs::create_dir_all(block.parent().unwrap())?;
        fs::write(&block, b"QA: staging path is a regular file")?;
        install();
        assert!(ui.get_busy(), "real pointer must start the install worker");
        wait();
        assert!(ui.get_show_app_dialog() && ui.get_app_dialog_error());
        assert!(ui.get_app_dialog_text().contains(&*block.to_string_lossy()), "{}", ui.get_app_dialog_text());
        assert_eq!(ui.get_tutorial_step(), 2);
        assert_eq!(fs::read_dir(&target)?.count(), 1);
        println!("Wizard injected staging failure: {}", ui.get_app_dialog_text());
        ui.invoke_app_dialog_primary();
        ui.invoke_install_progress_closed();
        fs::remove_file(block)?;

        install();
        ui.invoke_install_progress_cancelled();
        wait();
        assert_eq!(ui.get_tutorial_step(), 2);
        assert!(ui.get_install_progress_title().contains("取消"));
        assert_eq!(fs::read_dir(&target)?.count(), 1);
        ui.invoke_install_progress_closed();
        fs::write(&payload, b"QA unknown component")?;
    }
    for cancel in [true, false] {
        install();
        assert!(ui.get_busy());
        wait();
        assert!(ui.get_show_app_dialog() && ui.get_app_dialog_confirm(), "{}", ui.get_app_dialog_text());
        assert!(!ui.get_install_progress_visible());
        assert_eq!(ui.get_app_dialog_primary_text(), "备份并切换");
        assert_eq!(ui.get_app_dialog_secondary_text(), "取消");
        assert!(ui.get_app_dialog_text().contains(".brt-payload-backups"));
        frame(&window, 980, 600);
        assert_eq!(fs::read(&payload)?, b"QA unknown component");
        assert_eq!(fs::read_dir(&target)?.count(), 2);
        if cancel {
            ui.invoke_app_dialog_secondary();
            assert!(!ui.get_show_app_dialog() && !ui.get_busy());
            assert_eq!(fs::read_dir(&target)?.count(), 2);
            if wizard { assert_eq!(ui.get_tutorial_step(), 2, "rejecting the switch must not advance"); }
        } else {
            ui.invoke_app_dialog_primary();
            assert!(!ui.get_show_app_dialog() && ui.get_busy());
            wait();
        }
    }
    assert!(!ui.get_app_dialog_error(), "{}", ui.get_app_dialog_text());
    assert_eq!(ui.get_install_progress_percent(), "100%");
    assert!(ui.get_install_progress_detail().contains(".brt-payload-backups"));
    assert_eq!(fs::read(&payload)?, fs::read(bundle.join("components/gameplay/live69/Payload.dll"))?);
    let backups = fs::read_dir(target.join(".brt-payload-backups"))?
        .collect::<std::io::Result<Vec<_>>>()?;
    assert_eq!(backups.len(), 1);
    assert_eq!(fs::read(backups[0].path().join("Payload.dll"))?, b"QA unknown component");
    if wizard {
        assert!(ui.get_install_progress_visible(), "player must see the 100% receipt");
        assert_eq!(ui.get_tutorial_step(), 3);
        println!("Wizard installed via pointer; 100% receipt: {}", ui.get_install_progress_detail());
        // 验证真实 GUI 会话文件已落盘，而不是只看屏幕上的错误文案。
        let match_file = fs::read_dir(session_logs)?.filter_map(|entry| entry.ok()).find_map(|entry| {
            let path = entry.path();
            if !path.file_name()?.to_str()?.ends_with(&format!("_{}.log", std::process::id())) { return None; }
            let log = fs::read_to_string(&path).ok()?;
            (log.contains(&*root.to_string_lossy()) && log.contains("[INSTALL] 安装失败")
                && log.contains("[INSTALL] 已收到取消请求") && log.contains("[INSTALL] 安装完成")).then_some(path)
        }).context("no matching GUI session with failure, cancellation and completion on disk")?;
        if let Some(dir) = std::env::var_os("BOUNDARY_UI_CAPTURE").map(PathBuf::from) {
            fs::create_dir_all(&dir)?;
            fs::copy(&match_file, dir.join("wizard-install-session.log"))?;
        }
        println!("Verified persisted GUI install log: {}", match_file.display());
        ui.invoke_install_progress_closed();
        frame(&window, 640, 480);
        click_guide(&ui, &window, 0);
        assert!(!ui.get_tutorial_active() && !ui.get_busy() && ui.get_page() == 0);
    }
    ui.hide()?;
    fs::remove_dir_all(&root)?;
    Ok(())
}
