/* Each form also works as a standard HTML POST when JavaScript is unavailable. */
(() => {
  "use strict";
  const notice = document.querySelector(".notice");
  if (!notice || !window.fetch || !window.URLSearchParams) return;

  function announce(text, error = false) {
    notice.textContent = text;
    notice.classList.toggle("error", error);
    notice.hidden = false;
  }
  for (const range of document.querySelectorAll("input[type=range]")) {
    range.addEventListener("input", () => {
      range.nextElementSibling.value = range.value + "%";
    });
  }
  let sending = false;
  for (const form of document.querySelectorAll(".controls form")) {
    form.addEventListener("submit", async (event) => {
      event.preventDefault();
      if (sending) return;
      const key = form.querySelector("[name=key]");
      const button = form.querySelector("[type=submit]");
      const data = new URLSearchParams(new FormData(form));
      sending = true;
      button.disabled = true;
      try {
        const response = await fetch(form.action, {
          method: "POST", body: data, credentials: "same-origin", cache: "no-store", referrerPolicy: "same-origin"
        });
        if (response.ok) {
          if (key) {
            key.value = "";
            announce("Ora scegli Approve sul display di Cody per usare la chiave.");
          } else {
            announce("Impostazione applicata su Cody.");
          }
        } else if (response.status === 410) {
          announce("Sessione terminata. Riapri Web setup su Cody e usa il nuovo QR.", true);
        } else if (response.status === 401) {
          window.location.assign("/");
        } else if (response.status === 409) {
          announce("Completa la richiesta in attesa sul display di Cody.", true);
        } else {
          announce("Cody non ha confermato la modifica. Controlla la sessione e il valore, poi riprova.", true);
        }
      } catch {
        announce("Connessione interrotta. Controlla il risultato su Cody prima di riprovare.", true);
      } finally {
        sending = false;
        button.disabled = false;
      }
    });
  }
  window.addEventListener("pagehide", () => {
    document.getElementById("project-key").value = "";
  });
})();
