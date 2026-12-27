"""Estilos CSS de la ventana."""

CSS = """
window.atlas { background-color: #0e1014; color: #e8ecf1; }
.atlas headerbar { background-color: #12151a; box-shadow: inset 0 -1px #252b34; }
.sidebar { background-color: #101318; border-right: 1px solid #252b34; }
.sidebar row { border-radius: 8px; padding: 10px 12px; margin: 2px 6px; color: #b4bdc9; }
.sidebar row:selected { background-color: #1e1a20; color: #e8ecf1; font-weight: 600; }
.sidebar row:selected image { color: #ff4d6d; }
.side-title { color: #6b7482; font-size: 11px; font-weight: 600; letter-spacing: 1px; margin: 14px 18px 4px 18px; }
.panel { background-color: #161a20; border: 1px solid #252b34; border-radius: 14px; padding: 16px 18px; }
.tile { background-color: #161a20; border: 1px solid #252b34; border-radius: 12px; padding: 12px 14px; }
.tile.ok { border-color: #1f4a39; } .tile.warn { border-color: #5a4524; } .tile.fail { border-color: #6a2a2f; }
.tile-title { color: #9aa4b2; font-size: 12px; }
.tile-value { font-family: "JetBrains Mono", monospace; font-weight: 600; font-size: 22px; }
.tile-sub { color: #8b95a3; font-size: 11px; }
.mono { font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace; }
.section-title { font-size: 14px; font-weight: 600; color: #c7cfda; }
.page-title { font-size: 22px; font-weight: 700; }
.dim { color: #9aa4b2; } .small { font-size: 11px; }
.pill { background-color: #1f252e; color: #c7cfda; border-radius: 999px; padding: 3px 10px;
        font-family: "JetBrains Mono", monospace; font-size: 12px; }
.pill.ok { background-color: #15241d; color: #7ff0bd; }
.pill.warn { background-color: #2a2116; color: #ffc77a; }
.pill.fail { background-color: #2a1717; color: #ff9b9b; }
.pill.accent { background-color: #2a141a; color: #ff8fa3; }
.pill.unknown { background-color: #1f252e; color: #9aa4b2; }
.icon-ok { color: #3ddc97; } .icon-warn { color: #ffc77a; } .icon-fail { color: #ff8a8a; }
.icon-unknown { color: #6aa8ff; }
.profile-card { background-color: #1b2028; border: 1px solid #2c333e; border-radius: 14px; padding: 14px; }
.profile-card.current { border-color: #2f8f66; background-color: #13201b;
                        background-image: linear-gradient(160deg, rgba(61, 220, 151, 0.12), rgba(61, 220, 151, 0) 60%);
                        box-shadow: 0 0 0 1px rgba(61, 220, 151, 0.18), 0 6px 18px rgba(61, 220, 151, 0.08); }
.profile-card.current .profile-name { color: #7ff0bd; }
.profile-card.current .pill { background-color: rgba(61, 220, 151, 0.12); color: #9ff5cf; }
.profile-card.current .pill.ok { background-color: #3ddc97; color: #0b1d15; font-weight: 700; }
button.applied, button.applied:disabled { background-color: rgba(61, 220, 151, 0.18); color: #7ff0bd;
                                          font-weight: 700; filter: none; opacity: 1; }
.chip.current { background-color: rgba(61, 220, 151, 0.13); border-color: #3ddc97; color: #9ff5cf; }
.chip.current image { color: #3ddc97; }
.profile-name { font-weight: 700; font-size: 15px; }
.profile-icon { color: #ff8fa3; }
.fx-card { background-color: #1b2028; border: 1px solid #2c333e; border-radius: 14px; padding: 14px 16px; }
.fx-card.on { border-color: #ff4d6d; }
.fx-name { font-weight: 700; font-size: 15px; }
.fx-value { font-family: "JetBrains Mono", monospace; font-size: 20px; font-weight: 600; color: #ff8fa3; }
.eq-band { font-family: "JetBrains Mono", monospace; font-size: 11px; color: #9aa4b2; }
.eq-db { font-family: "JetBrains Mono", monospace; font-size: 11px; color: #ff8fa3; }
.statusbar { background-color: #101318; border-top: 1px solid #252b34; padding: 6px 16px; color: #8b95a3;
             font-size: 12px; }
.check-row { padding: 10px 4px; border-bottom: 1px solid #222831; }
.fix { background-color: #0e1014; border: 1px solid #252b34; border-radius: 8px; padding: 6px 10px;
       font-family: "JetBrains Mono", monospace; font-size: 12px; }
.log { background-color: #0b0d10; border: 1px solid #252b34; border-radius: 10px; }
.log text { background-color: #0b0d10; color: #c7cfda; }
.hero { background: linear-gradient(135deg, #2a141a 0%, #161a20 60%); border: 1px solid #3a2028;
        border-radius: 16px; padding: 18px 20px; }
.hero-title { font-size: 20px; font-weight: 700; }
.big-button { padding: 10px 18px; font-weight: 600; }
scale.accent trough highlight { background-color: #ff4d6d; }
scale.eq trough { min-width: 6px; }
scale.eq trough highlight { background-color: #ff4d6d; }
.warnbox { background-color: #2a2116; color: #ffd9a3; border-radius: 10px; padding: 10px 12px; }

/* --- estética moderna: insignias con icono, transiciones, tarjetas con tinte de estado --- */
.badge { border-radius: 11px; background-color: #1f252e; color: #9aa4b2; }
.badge.small-badge { border-radius: 8px; }
.badge.big { border-radius: 20px; }
.badge.ok { background-color: rgba(61, 220, 151, 0.13); color: #3ddc97; }
.badge.warn { background-color: rgba(255, 199, 122, 0.13); color: #ffc77a; }
.badge.fail { background-color: rgba(255, 107, 107, 0.15); color: #ff8a8a; }
.badge.unknown { background-color: rgba(106, 168, 255, 0.12); color: #6aa8ff; }
.badge.accent { background-color: rgba(255, 77, 109, 0.14); color: #ff8fa3; }
.badge.violet { background-color: rgba(167, 139, 250, 0.14); color: #c4b5fd; }
.badge.cyan { background-color: rgba(56, 189, 248, 0.13); color: #7dd3fc; }
.tile, .panel, .profile-card, .fx-card, .hero, .badge, .pill {
    transition: border-color 250ms ease, background-color 250ms ease, color 250ms ease; }
.tile:hover { background-color: #1a1f26; }
.profile-card:hover, .fx-card:hover { background-color: #1f252e; }
.tile.ok { background-image: linear-gradient(160deg, rgba(61, 220, 151, 0.07), rgba(61, 220, 151, 0) 55%); }
.tile.warn { background-image: linear-gradient(160deg, rgba(255, 199, 122, 0.07), rgba(255, 199, 122, 0) 55%); }
.tile.fail { background-image: linear-gradient(160deg, rgba(255, 107, 107, 0.09), rgba(255, 107, 107, 0) 55%); }
.tile-state { font-weight: 700; font-size: 15px; }
.tile-state.ok { color: #7ff0bd; } .tile-state.warn { color: #ffc77a; } .tile-state.fail { color: #ff9b9b; }
.tile-state.unknown { color: #9fc4ff; }
.pill image { margin-right: 2px; }
.hero.ok { background: linear-gradient(135deg, #10261d 0%, #161a20 62%); border-color: #1f4a39; }
.hero.fail { background: linear-gradient(135deg, #2e1416 0%, #161a20 62%); border-color: #6a2a2f; }
.section-icon { color: #ff8fa3; }
.chip { border-radius: 999px; padding: 8px 16px; background-color: #1b2028; border: 1px solid #2c333e;
        font-weight: 600; }
.chip:hover { background-color: #232a34; border-color: #ff4d6d; }
.chip image { color: #ff8fa3; }
.sidebar row { transition: background-color 200ms ease, color 200ms ease; }
.sidebar row:hover { background-color: #171b21; }
.sidebar row:selected { box-shadow: inset 3px 0 #ff4d6d; }
.brand { font-size: 15px; font-weight: 800; letter-spacing: 0.5px; }
.brand-sub { font-size: 10px; color: #8b95a3; letter-spacing: 0.5px; }
.atlas headerbar { background-image: linear-gradient(180deg, #151920, #12151a);
                   box-shadow: inset 0 -1px #252b34, inset 0 -2px rgba(255, 77, 109, 0.06); }
.title-chip { background-color: #1b2028; border: 1px solid #2c333e; border-radius: 999px; padding: 3px 12px 3px 8px;
              color: #c7cfda; font-size: 12px; }
.title-chip image { color: #ff8fa3; }
.pill.accent image { color: #ff8fa3; }
.mode-switch button { padding: 4px 12px; }
.mode-switch button:checked { background-color: rgba(255, 77, 109, 0.22); color: #ffc2cd; }
.active-tag { color: #3ddc97; font-size: 11px; font-weight: 700; letter-spacing: 1px; }
/* insignias de la barra de título: punto de color con icono + texto */
.hb-chip { border-radius: 999px; padding: 3px 12px 3px 4px; font-size: 12px; font-weight: 600;
           background-color: #1b2028; border: 1px solid #2c333e; color: #c7cfda; }
.hb-dot { border-radius: 999px; background-color: #2c333e; color: #c7cfda; }
.hb-chip.ok { background-color: rgba(61, 220, 151, 0.09); border-color: rgba(61, 220, 151, 0.32); color: #7ff0bd; }
.hb-chip.ok .hb-dot { background-color: #3ddc97; color: #0b1d15; }
.hb-chip.warn { background-color: rgba(255, 199, 122, 0.09); border-color: rgba(255, 199, 122, 0.32);
                color: #ffd9a3; }
.hb-chip.warn .hb-dot { background-color: #ffc77a; color: #2a1c08; }
.hb-chip.fail { background-color: rgba(255, 107, 107, 0.12); border-color: rgba(255, 107, 107, 0.45);
                color: #ffb3b3; }
.hb-chip.fail .hb-dot { background-color: #ff6b6b; color: #2a0b0b; }
.hb-chip.unknown .hb-dot { background-color: #6aa8ff; color: #0b1626; }
.hb-chip.accent { background-color: rgba(255, 77, 109, 0.09); border-color: rgba(255, 77, 109, 0.32);
                  color: #ffc2cd; }
.hb-chip.accent .hb-dot { background-color: #ff4d6d; color: #1a0709; }
.hb-chip.profile { background-color: rgba(61, 220, 151, 0.09); border-color: rgba(61, 220, 151, 0.32);
                   color: #9ff5cf; }
.hb-chip.profile .hb-dot { background-color: #3ddc97; color: #0b1d15; }
"""

CSS_ACCENT_OLD = "@define-color accent_bg_color #ff4d6d; @define-color accent_color #ff8fa3; " \
                 "@define-color accent_fg_color #1a0709;"

CSS_ACCENT_VARS = ":root { --accent-bg-color: #ff4d6d; --accent-color: #ff8fa3; --accent-fg-color: #1a0709; }"
