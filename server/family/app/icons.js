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

    "Files": "M3.500 6.500h6l2 2h9v10h-17z",
    "Calculator": "M6 3h12v18H6zM9 7h6M9 12h.01M12 12h.01M15 12h.01M9 16h.01M12 16h.01M15 16h.01",
    "Settings": "M12 9a3 3 0 1 0 0 6a3 3 0 0 0 0-6zM12 2.500v3M12 18.500v3M2.500 12h3M18.500 12h3M5.300 5.300l2.100 2.100M16.600 16.600l2.100 2.100M18.700 5.300l-2.100 2.100M7.400 16.600l-2.100 2.100",
    "Blocksmith": "M12 3l8 4.500v9L12 21l-8-4.500v-9zM4 7.500l8 4.500 8-4.500M12 12v9",
    "Gallery": "M4 5h16v14H4zM4 16l5-5 4 4 2.500-2.500L20 17M15.500 9h.01",
    "Task Manager": "M3 12h4l2.500-7 5 14 2.500-7h4",
    "R3lay": "M4 5h16v11H10l-5 4v-4H4z",
    "Camera": "M4 8h3.500L9 5.500h6L16.500 8H20v11H4zM12 16.500a3.200 3.200 0 1 0 0-6.400a3.200 3.200 0 0 0 0 6.400z",
    "LiteConnekt": "M5 8h13l-3.500-3.500M19 16H6l3.500 3.500",
    "Brickfit": "M4 4h7v7H4zM13 13h7v7h-7zM4 13h7v7H4z",
    "Snake": "M4 18h7a3 3 0 0 0 0-6H9a3 3 0 0 1 0-6h7M19 6h.01",
    "Stackfall": "M9 3.500h6v6H9zM4 14.500h6v6H4zM10 14.500h6v6h-6zM16 14.500h4v6h-4",
    "Traffic Racer": "M5 16v-5l2-5h10l2 5v5zM5 11h14M7.500 16v3M16.500 16v3M8 13.500h.01M16 13.500h.01",
    "Browser": "M12 21a9 9 0 1 0 0-18a9 9 0 0 0 0 18zM3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18",
    "Music": "M9 18V5.500l10-2V16M9 18a3 3 0 1 1-6 0a3 3 0 0 1 6 0zM19 16a3 3 0 1 1-6 0a3 3 0 0 1 6 0z",
    "Weather": "M7 18a4 4 0 0 1-.5-8A6 6 0 0 1 18 11a3.500 3.500 0 0 1-.5 7z",
    "Melon Knife": "M4 20l5-5M9 15L20 4c.5 7-3 12-8 13z",
    "LiteSuite": "M6 3h8l4 4v14H6zM14 3v4h4M9 12h6M9 16h6",
};

// The colour behind each app's icon (a hue).
const HUES = {
    "Files": 212, "Calculator": 160, "Settings": 230, "Blocksmith": 28, "Gallery": 280, "Task Manager": 190,
    "R3lay": 250, "Camera": 345, "LiteConnekt": 200, "Brickfit": 36, "Snake": 135, "Stackfall": 265,
    "Traffic Racer": 8, "Browser": 215, "Music": 320, "Weather": 195, "Melon Knife": 105, "LiteSuite": 224,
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
    tile.className = "tile app";
    tile.style.setProperty("--hue", HUES[name] === undefined ? 220 : HUES[name]);
    tile.append(icon(name));
    return tile;
}
