function escapeHtml(valor) {
  const div = document.createElement('div');
  div.textContent = valor;
  return div.innerHTML;
}

let intervaloTrafico = null;

function getToken() {
  return localStorage.getItem('nm_token');
}

function mostrarLogin(mensaje) {
  if (intervaloTrafico) { clearInterval(intervaloTrafico); intervaloTrafico = null; }
  localStorage.removeItem('nm_token');
  document.getElementById('dashboard').style.display = 'none';
  document.getElementById('login').style.display = 'block';
  document.getElementById('login-error').textContent = mensaje || '';
}

function mostrarDashboard() {
  document.getElementById('login').style.display = 'none';
  document.getElementById('dashboard').style.display = 'block';
  cargarDispositivos();
  cargarConexiones();
  cargarTrafico();
  if (!intervaloTrafico) intervaloTrafico = setInterval(cargarTrafico, 3000);
}

// Wrapper de fetch para /api/*: agrega el Bearer token y, si el
// servidor responde 401 (token invalido o vencido), vuelve al login.
async function fetchApi(url, opciones = {}) {
  opciones.headers = Object.assign({}, opciones.headers, {
    'Authorization': 'Bearer ' + getToken()
  });
  const res = await fetch(url, opciones);
  if (res.status === 401) {
    mostrarLogin('Sesión vencida, iniciá sesión de nuevo.');
    throw new Error('401');
  }
  return res;
}

document.getElementById('form-login').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const form = ev.target;
  const cuerpo = new URLSearchParams({
    usuario: form.usuario.value,
    clave: form.clave.value
  }).toString();

  const res = await fetch('/login', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: cuerpo
  });
  const datos = await res.json();

  if (!res.ok || !datos.token) {
    document.getElementById('login-error').textContent = datos.error || 'Login fallido';
    return;
  }

  localStorage.setItem('nm_token', datos.token);
  form.reset();
  mostrarDashboard();
});

async function cargarDispositivos() {
  const res = await fetchApi('/api/dispositivos');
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
      await fetchApi('/api/dispositivos?id=' + btn.dataset.id, { method: 'DELETE' });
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

  await fetchApi('/api/dispositivos', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: cuerpo
  });

  form.reset();
  cargarDispositivos();
});

async function cargarConexiones() {
  const res = await fetchApi('/api/conexiones');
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
  const res = await fetchApi('/api/trafico');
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

if (getToken()) {
  mostrarDashboard();
}
