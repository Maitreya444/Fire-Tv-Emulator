package com.khel.app.library

import android.annotation.SuppressLint
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.ProgressBar
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView
import com.khel.app.R
import com.khel.app.data.Card

/** What a card shows besides its picture. */
sealed interface Mark {
    /** Not on this TV, but in the store. */
    data object InStore : Mark
    data class Arriving(val percent: Int) : Mark
    data object OnThisTv : Mark
}

/** Games as cards with their pictures. The one you are on grows and gets a frame. */
class CardAdapter<T : Card>(
    private val pictures: PictureLoader,
    private val mark: (T) -> Mark?,
    private val onFocused: (game: T, position: Int) -> Unit,
    private val onChosen: (T) -> Unit,
) : RecyclerView.Adapter<CardAdapter.CardHolder>() {

    private var games: List<T> = emptyList()

    @SuppressLint("NotifyDataSetChanged")  // everything can be different
    fun show(games: List<T>) {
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
        pictures.show(holder.picture, game.picture, holder.itemView.layoutParams.width) {
            holder.title.visibility = View.GONE
        }
        holder.show(mark(game))
        holder.itemView.setOnClickListener { onChosen(game) }
        holder.itemView.setOnFocusChangeListener { card, focused ->
            val size = if (focused) FOCUSED_SIZE else 1f
            card.animate().scaleX(size).scaleY(size).setDuration(GROW_MS)
            if (focused) onFocused(game, holder.bindingAdapterPosition.coerceAtLeast(0))
        }
    }

    /** Only the marks of the cards in [list], which shows this: anything more would make them flicker. */
    fun refreshMarks(list: RecyclerView) {
        for (i in 0 until list.childCount) {
            val holder = list.getChildViewHolder(list.getChildAt(i)) as CardHolder
            games.getOrNull(holder.bindingAdapterPosition)?.let { holder.show(mark(it)) }
        }
    }

    class CardHolder(view: View) : RecyclerView.ViewHolder(view) {
        val title: TextView = view.findViewById(R.id.cardTitle)
        val picture: ImageView = view.findViewById(R.id.cardPicture)
        private val icon: ImageView = view.findViewById(R.id.cardMark)
        private val progress: ProgressBar = view.findViewById(R.id.cardProgress)

        fun show(mark: Mark?) {
            icon.visibility = if (mark == Mark.InStore || mark == Mark.OnThisTv) View.VISIBLE else View.GONE
            icon.setImageResource(if (mark == Mark.OnThisTv) R.drawable.ic_check else R.drawable.ic_download)
            progress.visibility = if (mark is Mark.Arriving) View.VISIBLE else View.GONE
            if (mark is Mark.Arriving) progress.progress = mark.percent
        }
    }

    private companion object {
        const val FOCUSED_SIZE = 1.1f
        const val GROW_MS = 120L
    }
}
