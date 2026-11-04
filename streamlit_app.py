"""
SUARA - Noise Monitoring System: Interactive 3D Product Showcase (Streamlit App)
Run with: streamlit run streamlit_app.py
"""

import streamlit as st
import streamlit.components.v1 as components
import os

st.set_page_config(
    page_title="SUARA — 3D Interactive Acoustic Showcase",
    page_icon="🔊",
    layout="wide",
    initial_sidebar_state="collapsed"
)

# Custom minimal dark styling
st.markdown("""
<style>
    /* Full bleed canvas embed */
    #MainMenu {visibility: hidden;}
    footer {visibility: hidden;}
    header {visibility: hidden;}
    .block-container {
        padding-top: 0rem;
        padding-bottom: 0rem;
        padding-left: 0rem;
        padding-right: 0rem;
        max-width: 100vw;
    }
    iframe {
        border: none;
        width: 100vw;
        height: 100vh;
        overflow: hidden;
    }
</style>
""", unsafe_allow_html=True)

# Path to the showcase directory
showcase_dir = os.path.join(os.path.dirname(__file__), "showcase")
index_path = os.path.join(showcase_dir, "index.html")

if os.path.exists(index_path):
    with open(index_path, "r", encoding="utf-8") as f:
        html_code = f.read()
    
    # Inline local css and scripts so it renders seamlessly anywhere (even in sandbox / cloud)
    styles_path = os.path.join(showcase_dir, "styles.css")
    if os.path.exists(styles_path):
        with open(styles_path, "r", encoding="utf-8") as f:
            css = f.read()
            html_code = html_code.replace('<link rel="stylesheet" href="styles.css">', f"<style>{css}</style>")

    assets_path = os.path.join(showcase_dir, "assets_data.js")
    if os.path.exists(assets_path):
        with open(assets_path, "r", encoding="utf-8") as f:
            assets_js = f.read()
            html_code = html_code.replace('<script src="assets_data.js"></script>', f"<script>{assets_js}</script>")

    three_path = os.path.join(showcase_dir, "vendor", "three.min.js")
    if os.path.exists(three_path):
        with open(three_path, "r", encoding="utf-8") as f:
            three_js = f.read()
            html_code = html_code.replace('<script src="vendor/three.min.js"></script>', f"<script>{three_js}</script>")

    orbit_path = os.path.join(showcase_dir, "vendor", "OrbitControls.js")
    if os.path.exists(orbit_path):
        with open(orbit_path, "r", encoding="utf-8") as f:
            orbit_js = f.read()
            html_code = html_code.replace('<script src="vendor/OrbitControls.js"></script>', f"<script>{orbit_js}</script>")

    app_path = os.path.join(showcase_dir, "app.js")
    if os.path.exists(app_path):
        with open(app_path, "r", encoding="utf-8") as f:
            app_js = f.read()
            html_code = html_code.replace('<script src="app.js"></script>', f"<script>{app_js}</script>")

    # Render full viewport 3D canvas
    components.html(html_code, height=920, scrolling=False)
else:
    st.error("Showcase build files not found.")

