(function () {
  "use strict";

  var body = document.body;
  var sidebar = document.getElementById("sidebar");
  var menuButton = document.getElementById("menu");
  var themeButton = document.getElementById("theme");
  var filter = document.getElementById("filter");
  var navLinks = Array.prototype.slice.call(document.querySelectorAll(".nav a"));
  var sections = Array.prototype.slice.call(document.querySelectorAll("main section"));

  // Mobile navigation.
  if (menuButton) {
    menuButton.addEventListener("click", function () {
      body.classList.toggle("nav-open");
    });
    sidebar.addEventListener("click", function (event) {
      if (event.target.tagName === "A") body.classList.remove("nav-open");
    });
  }

  // Theme toggle; defaults to the system preference.
  var stored = null;
  try { stored = window.localStorage.getItem("astmeta-doc-theme"); } catch (e) {}
  if (stored === "dark" || stored === "light") {
    document.documentElement.setAttribute("data-theme", stored);
  }
  if (themeButton) {
    themeButton.addEventListener("click", function () {
      var current = document.documentElement.getAttribute("data-theme");
      if (!current) {
        current = window.matchMedia("(prefers-color-scheme: dark)").matches
          ? "dark" : "light";
      }
      var next = current === "dark" ? "light" : "dark";
      document.documentElement.setAttribute("data-theme", next);
      try { window.localStorage.setItem("astmeta-doc-theme", next); } catch (e) {}
    });
  }

  // TOC filtering.
  if (filter) {
    filter.addEventListener("input", function () {
      var query = filter.value.trim().toLowerCase();
      navLinks.forEach(function (link) {
        var text = (link.textContent + " " + link.getAttribute("href")).toLowerCase();
        link.classList.toggle("hidden", query !== "" && text.indexOf(query) === -1);
      });
      sections.forEach(function (section) {
        var text = section.textContent.toLowerCase();
        var matched = query === "" || text.indexOf(query) !== -1;
        section.classList.toggle("hidden", !matched);
      });
    });
  }

  // Highlight the section currently in view.
  if ("IntersectionObserver" in window) {
    var byId = {};
    navLinks.forEach(function (link) {
      var id = link.getAttribute("href").replace("#", "");
      byId[id] = link;
    });
    var observer = new IntersectionObserver(function (entries) {
      entries.forEach(function (entry) {
        if (!entry.isIntersecting) return;
        navLinks.forEach(function (link) { link.classList.remove("active"); });
        var link = byId[entry.target.id];
        if (link) link.classList.add("active");
      });
    }, { rootMargin: "-15% 0px -70% 0px", threshold: 0 });
    sections.forEach(function (section) { observer.observe(section); });
  }

  // Copy buttons for code blocks.
  Array.prototype.forEach.call(document.querySelectorAll("pre"), function (pre) {
    var button = document.createElement("button");
    button.className = "copy";
    button.type = "button";
    button.textContent = "复制";
    button.addEventListener("click", function () {
      var code = pre.querySelector("code");
      var text = code ? code.innerText : pre.innerText;
      var done = function () {
        button.textContent = "已复制";
        window.setTimeout(function () { button.textContent = "复制"; }, 1200);
      };
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(text).then(done, function () {});
      } else {
        var area = document.createElement("textarea");
        area.value = text;
        document.body.appendChild(area);
        area.select();
        try { document.execCommand("copy"); done(); } catch (e) {}
        document.body.removeChild(area);
      }
    });
    pre.appendChild(button);
  });
})();
