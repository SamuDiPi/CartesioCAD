#version 440
// Motore di disegno: il colore del vertice (premoltiplicato per l'alfa).

layout(location = 0) in vec4 coloreVertice;
layout(location = 0) out vec4 coloreFinale;

void main()
{
    coloreFinale = coloreVertice;
}
