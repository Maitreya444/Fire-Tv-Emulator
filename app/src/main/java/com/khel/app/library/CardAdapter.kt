package com.khel.app.library

import android.annotation.SuppressLint
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView
import com.khel.app.R
import com.khel.app.data.Game
import java.io.File

/** Games as cards with their pictures. The one you are on grows and gets a frame. */
class CardAdapter(
    private val pictures: PictureLoader,
    private val onFocused: (game: Game, position: Int) -> Unit,
    private val onChosen: (Game) -> Unit,
) : RecyclerView.Adapter<CardAdapter.CardHolder>() {

    private var games: List<Game> = emptyList()

    @SuppressLint("NotifyDataSetChanged")  // everything can be different
    fun show(games: List<Game>) {
        if (games == this.games) return
        this.games = games
        notifyDataSetChanged()
    }

    override fun getItemCount() = games.size

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
        CardHolder(LayoutInflater.from(parent.context).inflate(R.layout.card, parent, false))

    override fun onBindViewHolder(holder: CardHolder, position: Int) {
        val game = games[position]
        holder.title.text = game.title
        holder.title.visibility = View.VISIBLE
        pictures.show(holder.picture, game.coverPath?.let(::File), holder.itemView.layoutParams.width) {
            holder.title.visibility = View.GONE
        }
        holder.itemView.setOnClickListener { onChosen(game) }
        holder.itemView.setOnFocusChangeListener { card, focused ->
            val size = if (focused) FOCUSED_SIZE else 1f
            card.animate().scaleX(size).scaleY(size).setDuration(GROW_MS)
            if (focused) onFocused(game, holder.bindingAdapterPosition.coerceAtLeast(0))
        }
    }

    class CardHolder(view: View) : RecyclerView.ViewHolder(view) {
        val title: TextView = view.findViewById(R.id.cardTitle)
        val picture: ImageView = view.findViewById(R.id.cardPicture)
    }

    private companion object {
        const val FOCUSED_SIZE = 1.1f
        const val GROW_MS = 120L
    }
}
