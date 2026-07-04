function escapeHtml(valor) {
  const div = document.createElement('div');
  div.textContent = valor;
  return div.innerHTML;
}

async function cargarDispositivos() {
  const res = await fetch('/api/dispositivos');
  const datos = await res.json();
  const tbody = document.querySelector('#tabla-dispositivos tbody');
  tbody.innerHTML = datos.map(d => `
    <tr>
      <td>${d.id}</td>
      <td>${escapeHtml(d.nombre)}</td>
      <td>${escapeHtml(d.ip)}</td>
      <td>${escapeHtml(d.mac)}</td>
      <td>${escapeHtml(d.tipo)}</td>
      <td class="${d.activo ? 'activo-si' : 'activo-no'}">${d.activo ? 'Sí' : 'No'}</td>
      <td><button class="eliminar" data-id="${d.id}">Eliminar</button></td>
    </tr>
  `).join('');

  tbody.querySelectorAll('button.eliminar').forEach(btn => {
    btn.addEventListener('click', async () => {
      await fetch('/api/dispositivos?id=' + btn.dataset.id, { method: 'DELETE' });
      cargarDispositivos();
    });
  });
}

document.getElementById('form-agregar').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const form = ev.target;
  const cuerpo = new URLSearchParams({
    nombre: form.nombre.value,
    ip: form.ip.value,
    mac: form.mac.value,
    tipo: form.tipo.value
  }).toString();

  await fetch('/api/dispositivos', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: cuerpo
  });

  form.reset();
  cargarDispositivos();
});

async function cargarConexiones() {
  const res = await fetch('/api/conexiones');
  const datos = await res.json();
  const tbody = document.querySelector('#tabla-conexiones tbody');
  tbody.innerHTML = datos.map(c => `
    <tr>
      <td>${c.id}</td>
      <td>${escapeHtml(c.extremo_a)}</td>
      <td>${escapeHtml(c.extremo_b)}</td>
      <td>${escapeHtml(c.tipo_cable)}</td>
    </tr>
  `).join('');
}

async function cargarTrafico() {
  const res = await fetch('/api/trafico');
  const datos = await res.json();

  const conteo = {};
  datos.forEach(p => { conteo[p.protocolo] = (conteo[p.protocolo] || 0) + 1; });
  const maximo = Math.max(1, ...Object.values(conteo));

  const chart = document.getElementById('chart-protocolos');
  chart.innerHTML = Object.entries(conteo).map(([protocolo, total]) => `
    <div class="barra-fila">
      <span class="barra-etiqueta">${escapeHtml(protocolo)}</span>
      <div class="barra" style="width:${(total / maximo * 300).toFixed(0)}px"></div>
      <span>${total}</span>
    </div>
  `).join('');

  const tbody = document.querySelector('#tabla-trafico tbody');
  tbody.innerHTML = datos.map(p => `
    <tr>
      <td>${escapeHtml(p.protocolo)}</td>
      <td>${escapeHtml(p.ip_origen)}</td>
      <td>${p.puerto_origen}</td>
      <td>${escapeHtml(p.ip_destino)}</td>
      <td>${p.puerto_destino}</td>
      <td>${p.tamanio}</td>
      <td>${escapeHtml(p.timestamp)}</td>
    </tr>
  `).join('');
}

cargarDispositivos();
cargarConexiones();
cargarTrafico();
setInterval(cargarTrafico, 3000);
