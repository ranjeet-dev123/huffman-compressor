document.querySelectorAll('.tab').forEach(tab => {
  tab.addEventListener('click', () => {
    document.querySelectorAll('.tab').forEach(t => t.classList.remove('active'));
    document.querySelectorAll('.panel').forEach(p => p.classList.remove('active'));
    tab.classList.add('active');
    document.getElementById('panel-' + tab.dataset.tab).classList.add('active');
  });
});

function setupPanel(name, endpoint) {
  const input   = document.getElementById('file-' + name);
  const dz      = document.getElementById('drop-' + name);
  const info    = document.getElementById('info-' + name);
  const btn     = document.getElementById('btn-' + name);
  const result  = document.getElementById('result-' + name);
  let selected  = null;

  function setFile(file) {
    selected = file;
    if (file) {
      info.textContent = `✓ ${file.name}  —  ${(file.size / 1024).toFixed(2)} KB`;
      btn.disabled = false;
    } else {
      info.textContent = '';
      btn.disabled = true;
    }
    result.classList.remove('show');
  }

  input.addEventListener('change', e => setFile(e.target.files[0]));

  dz.addEventListener('click', () => input.click());
  dz.addEventListener('dragover', e => { e.preventDefault(); dz.classList.add('dragover'); });
  dz.addEventListener('dragleave', () => dz.classList.remove('dragover'));
  dz.addEventListener('drop', e => {
    e.preventDefault();
    dz.classList.remove('dragover');
    if (e.dataTransfer.files.length) setFile(e.dataTransfer.files[0]);
  });

  btn.addEventListener('click', async () => {
    if (!selected) return;
    btn.disabled = true;
    btn.textContent = '⏳ Processing…';

    const fd = new FormData();
    fd.append('file', selected);

    try {
      const res = await fetch(endpoint, { method: 'POST', body: fd });
      if (!res.ok) throw new Error('Server error ' + res.status);

      const disp = res.headers.get('Content-Disposition') || '';
      const m = disp.match(/filename="([^"]+)"/);
      const dlName = m ? m[1] : 'output.bin';

      const blob = await res.blob();
      const url  = URL.createObjectURL(blob);
      const a    = document.createElement('a');
      a.href = url;
      a.download = dlName;
      document.body.appendChild(a);
      a.click();
      a.remove();
      URL.revokeObjectURL(url);

      const origSize = selected.size;
      const newSize  = blob.size;
      let stats = `✔ Success!\nDownloaded: ${dlName}\nOutput size: ${(newSize/1024).toFixed(2)} KB`;
      if (endpoint === '/compress') {
        const ratio = (100 * newSize / origSize).toFixed(2);
        const saved = (100 - ratio).toFixed(2);
        stats += `\nRatio: ${ratio}%   (saved ${saved}%)`;
      }
      result.textContent = stats;
      result.className = 'result show success';
    } catch (err) {
      result.textContent = '✘ Error: ' + err.message;
      result.className = 'result show error';
    } finally {
      btn.disabled = false;
      btn.textContent = endpoint === '/compress' ? '🗜 Compress Now' : '📂 Decompress Now';
    }
  });
}

setupPanel('compress',   '/compress');
setupPanel('decompress', '/decompress');