#version 440
// Motore di disegno: vertici del disegno caricati una volta sola sulla GPU. A ogni fotogramma cambia solo la
// trasformazione della vista. Il livello di dettaglio (testi minuscoli come trattini, tratteggi fitti come tinta
// tenue) lo decide il processore per tratti interi: quelli nascosti non si disegnano proprio.

layout(location = 0) in vec2 posizione;     // coordinate locali della scena
layout(location = 1) in vec4 colore;        // premoltiplicato per l'alfa

layout(location = 0) out vec4 coloreVertice;

layout(std140, binding = 0) uniform Vista {
    mat4 matrice;      // coordinate locali -> clip
    float opacita;
};

void main()
{
    coloreVertice = colore * opacita;
    gl_Position = matrice * vec4(posizione, 0.0, 1.0);
}
