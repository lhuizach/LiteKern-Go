// Go Family: the page's own line icons (24 x 24, drawn with the text colour), one family for the
// interface and for the phone's apps.
"use strict";

const ICONS = {
    today: "M3 11.5 12 4l9 7.5M5.5 10v9.5h4.5v-5h4v5h4.5V10",
    rules: "M4 7h10M18 7h2M4 17h4M12 17h8M14 7a2 2 0 1 0 4 0a2 2 0 1 0-4 0M8 17a2 2 0 1 0 4 0a2 2 0 1 0-4 0",
    apps: "M4 4h6v6H4zM14 4h6v6h-6zM4 14h6v6H4zM14 14h6v6h-6z",
    more: "M12 12a4 4 0 1 0 0-8a4 4 0 0 0 0 8zM4.5 20c1.2-3.6 4-5 7.5-5s6.3 1.4 7.5 5",
    lock: "M7.5 11V8a4.5 4.5 0 0 1 9 0v3M6 11h12a1 1 0 0 1 1 1v7a1 1 0 0 1-1 1H6a1 1 0 0 1-1-1v-7a1 1 0 0 1 1-1z",
    unlock: "M7.5 11V8a4.5 4.5 0 0 1 8.7-1.6M6 11h12a1 1 0 0 1 1 1v7a1 1 0 0 1-1 1H6a1 1 0 0 1-1-1v-7a1 1 0 0 1 1-1z",
    clock: "M12 21a9 9 0 1 0 0-18a9 9 0 0 0 0 18zM12 7.5V12l3 2",
    moon: "M20 14.5A8.5 8.5 0 0 1 9.5 4a8.5 8.5 0 1 0 10.5 10.5z",
    games: "M7 7.5h10a5 5 0 0 1 4.8 6.4c-.9 3.2-3.5 3.4-5.3 1.1L15 13.500H9L7.500 15c-1.800 2.300-4.400 2.100-5.300-1.1A5 5 0 0 1 7 7.5zM8 9.500v3M6.500 11h3M16 11h.01",
    chevron: "M9.500 5.500 16 12l-6.500 6.500",
    check: "M5 12.5l4.5 4.500L19 7.500",
    bell: "M6 16v-5a6 6 0 0 1 12 0v5l1.500 2h-15zM10 20.500h4",
    power: "M12 3v8M7.500 6.200a8 8 0 1 0 9 0",
    reset: "M20 12a8 8 0 1 1-2.300-5.600M20 4v4.500h-4.500",
    signout: "M10 4H5v16h5M14.500 8l4 4-4 4M18.500 12H9",
    link: "M9 15l6-6M10.500 6.500l1-1a4.200 4.200 0 0 1 6 6l-1 1M13.500 17.500l-1 1a4.200 4.200 0 0 1-6-6l1-1",
    unlink: "M10.500 6.500l1-1a4.200 4.200 0 0 1 6 6l-1 1M13.500 17.500l-1 1a4.200 4.200 0 0 1-6-6l1-1M4 4l16 16",
    mail: "M4 6h16v12H4zM4.500 7l7.500 6 7.500-6",
    people: "M9 11a3.500 3.500 0 1 0 0-7a3.500 3.500 0 0 0 0 7zM3 20c.8-3.400 3-5 6-5s5.200 1.600 6 5M16 4.500a3.200 3.200 0 0 1 0 6.200M17.500 15.300c1.900.6 3.100 2.200 3.500 4.700",
    shield: "M12 3l7 3v5c0 5-3 8.500-7 10-4-1.500-7-5-7-10V6zM9 12l2.200 2.200L15.500 10",
    wait: "M12 3a9 9 0 1 0 9 9",
};

// The phone's own app icons, by the name the phone reports: assets/icons of this repository,
// copied beside the page as appicons/ by whatever serves or builds it. An app that isn't here gets a
// plain tile.
const APP_ICONS = {
    "Blocksmith": "blocksmith", "Brickfit": "brickfit", "Browser": "webkit", "Calculator": "calculator",
    "Camera": "camera", "Class Charts": "classcharts", "Clock": "clock", "Family": "family", "Files": "files", "Gallery": "gallery",
    "LiteConnekt": "connekt", "LiteSuite": "litesuite", "Log": "log", "Melon Knife": "melonknife",
    "Music": "music", "R3lay": "r3lay", "Settings": "settings", "Snake": "snake", "Stackfall": "stackfall",
    "Task Manager": "taskmgr", "Traffic Racer": "trafficracer", "Weather": "weather", "Web": "browser",
};

function icon(name, cls) {
    const ns = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(ns, "svg");
    svg.setAttribute("viewBox", "0 0 24 24");
    svg.setAttribute("class", "icon" + (cls ? " " + cls : ""));
    svg.setAttribute("aria-hidden", "true");
    const path = document.createElementNS(ns, "path");
    path.setAttribute("d", ICONS[name] || ICONS.apps);
    svg.append(path);
    return svg;
}

function appTile(name) {
    const tile = document.createElement("span");
    const file = Object.hasOwn(APP_ICONS, name) ? APP_ICONS[name] : null;
    tile.className = "tile app" + (file ? " own" : "");
    if (file) {
        const img = document.createElement("img");
        img.src = "appicons/" + file + ".png";
        img.alt = "";                               // the name is written beside it
        tile.append(img);
    } else
        tile.append(icon("apps"));
    return tile;
}
